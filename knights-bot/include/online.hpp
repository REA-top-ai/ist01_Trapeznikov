#pragma once
#include <kf/sdk/Client.hpp>
#include <termios.h>
#include <thread>
#include <kf/sdk/udp/IUdpClient.hpp>
#include <unistd.h>
namespace duel {
template <class T> T checked(kf::Result<T> result) {
    if (!result)
        throw runtime_error(result.error().message);
    return move(*result);
}
Point point(kf::Position p) { return {p.x, p.y}; }
Fighter convert(const kf::FighterState &raw) {
    Fighter f;
    f.p = point(raw.position);
    if (!inside(f.p))
        throw runtime_error("invalid fighter position");
    f.d = int(kf::parseDirection(raw.direction).value());
    f.w = int(kf::parseMainWeapon(raw.mainWeapon).value());
    f.o = int(kf::parseOffhandItem(raw.offhandItem).value());
    f.hp = raw.hitPoints;
    for (auto &bonus : raw.activeBonuses) {
        auto k = kf::parseBonusType(bonus);
        f.horse |= k == kf::BonusType::Horse;
        f.reverse |= k == kf::BonusType::Reverse;
        f.ring |= k == kf::BonusType::Ring;
    }
    return f;
}
State snapshot(const kf::MatchState &raw, bool first, const State &prev) {
    State s;
    s.first = first;
    s.turn = raw.turnNumber;
    s.edge = raw.boundsMin.x;
    s.a = convert(first ? raw.fighter1 : raw.fighter2);
    s.b = convert(first ? raw.fighter2 : raw.fighter1);
    s.storm = prev.storm;
    for (auto &l : raw.bonuses) {
        int k = int(kf::parseBonusType(l.type).value());
        if (!l.isCollected && !l.isDestroyed)
            s.loot.push_back({point(l.position), k, l.hitPoints});
        if (l.isCollected && k == Storm && s.turn == prev.turn + 1 &&
            any_of(prev.loot.begin(), prev.loot.end(), [](Loot x) { return x.k == Storm; }))
            s.storm = s.turn + 5;
    }
    auto update = [&](Fighter &f, Fighter g, Fighter last) {
        Point delta{f.p.x - g.p.x, f.p.y - g.p.y};
        if (g.ring && max(abs(delta.x), abs(delta.y)) == 1) {
            f.push = delta;
            f.turns = 2;
        } else if (last.turns > s.turn - prev.turn) {
            f.push = last.push;
            f.turns = last.turns - s.turn + prev.turn;
        }
    };
    update(s.a, s.b, prev.a);
    update(s.b, s.a, prev.b);
    return s;
}

string password() {
    termios old{};
    bool tty = isatty(STDIN_FILENO);
    if (tty) {
        if (tcgetattr(STDIN_FILENO, &old))
            throw runtime_error("Cannot protect input");
        auto hidden = old;
        hidden.c_lflag &= ~ECHO;
        if (tcsetattr(STDIN_FILENO, TCSANOW, &hidden))
            throw runtime_error("Cannot protect input");
        cerr << "Password: ";
    }
    string secret;
    getline(cin, secret);
    if (tty) {
        tcsetattr(STDIN_FILENO, TCSANOW, &old);
        cerr << '\n';
    }
    if (!secret.empty() && secret.back() == '\r')
        secret.pop_back();
    if (secret.empty())
        throw runtime_error("Missing password");
    return secret;
}
struct Relay final : kf::udp::IUdpClient {
    kf::Result<size_t> send(const string& host,int port,span<const byte> data) override {
        return send(host,port,string_view(reinterpret_cast<const char*>(data.data()),data.size()));
    }
    kf::Result<size_t> send(const string& host,int port,string_view data) override {
        if (host!="109.172.87.217" || port!=5050 || isatty(1)) throw runtime_error("Relay unavailable");
        cout<<"PACKET "<<data<<endl;
        return data.size();
    }
};
int online(int argc, char **argv) {
    string mode = argv[1];
    kf::Config cfg("https://knights-fight.ru/api");
    cfg.udpHost = "knights-fight.ru";
    cfg.udpPort = 5050;
    bool panel = getenv("KF_PANEL") != nullptr;
    kf::Client client(cfg,nullptr,panel && getenv("KF_RELAY") ? make_shared<Relay>() : nullptr);
    if(panel && mode=="login" && argc==3){checked(client.login(argv[2],password()));return 0;}
    if(panel && mode=="register" && argc==3){checked(client.createChallenger(argv[2],password()));return 0;}
    if (mode == "list") {
        auto games = checked(client.listDuels());
        cout << games.size() << " open duels\n";
        for (auto &game : games)
            cout << game.id << " " << game.challenger << '\n';
        return 0;
    }
    if (mode == "watch" && argc == 3) {
        auto raw = checked(client.matchState(argv[2]));
        cout << raw.status << " " << raw.turnNumber << '\n';
        return 0;
    }
    bool join = mode == "duel";
    if ((!join && mode != "host" && mode != "ranked") || argc < (join ? 4 : 3))
        throw runtime_error(
            "list | watch ID | duel NAME ID [depth] | host NAME [depth] | ranked NAME [depth]");
    string name = argv[2];
    int index = join ? 4 : 3;
    int depth = argc > index ? stoi(argv[index]) : 2;
    if (depth < 1 || depth > 10)
        throw runtime_error("Invalid depth");
    checked(client.login(name, password()));
    string id;
    if (mode == "host") {
        id = checked(client.openDuel()).id;
        cout << (panel ? "OPEN " : "Open duel ") << id << endl;
    }
    kf::LobbyJoin match;
    for (int attempt = 0; attempt < 10; ++attempt) {
        auto r = join             ? client.joinDuel(argv[3])
                 : mode == "host" ? client.waitForDuel(id)
                                  : client.joinLobby();
        if (!join && !r && r.error().httpStatus == 408)
            continue;
        match = checked(move(r));
        if (!match.matchId.empty() || join)
            break;
        this_thread::sleep_for(chrono::seconds(1));
    }
    if (match.matchId.empty())
        throw runtime_error("Match not started");
    cout << "https://knights-fight.ru/match/" << match.matchId << endl;
    if(panel) cout<<"RIVAL "<<nlohmann::json(match.opponent).dump()<<endl;
    History history;
    State previous;
    previous.turn = -1;
    unsigned seq = 0;
    auto stream = client.openStream(match.matchId);
    auto until = chrono::steady_clock::now() + chrono::minutes(4);
    int errors = 0;
    while (chrono::steady_clock::now() < until) {
        optional<kf::MatchState> state;
        if (stream && *stream) {
            auto event = (*stream)->poll(chrono::milliseconds(450));
            if (!event)
                stream->reset();
            else if (*event && !(*event)->state.status.empty())
                state = move((*event)->state);
        }
        if (!state) {
            auto snapshotResult = client.matchState(match.matchId);
            if (!snapshotResult) {
                if (++errors >= 5)
                    throw runtime_error(snapshotResult.error().message);
                this_thread::sleep_for(chrono::milliseconds(200));
                continue;
            }
            errors = 0;
            state = move(*snapshotResult);
            if (!stream || !*stream)
                stream = client.openStream(match.matchId);
        }
        auto &raw = *state;
        if (raw.status == "Finished") {
            if(panel){
                auto& f=raw.fighter1.name==name?raw.fighter1:raw.fighter2;
                auto& g=raw.fighter1.name==name?raw.fighter2:raw.fighter1;
                cout<<"RESULT "<<nlohmann::json{{"turn",raw.turnNumber},{"hp",f.hitPoints},{"enemy",g.hitPoints},{"sent",seq},{"weapon",f.mainWeapon}}.dump()<<endl;
            }
            cout << "Finished: " << raw.winner << endl;
            return 0;
        }
        if (raw.status != "InProgress" || raw.turnNumber <= previous.turn)
            continue;
        bool first = raw.fighter1.name == name;
        if (!first && raw.fighter2.name != name)
            throw runtime_error("Wrong match");
        if (!raw.fighter1.isAlive || !raw.fighter2.isAlive)
            continue;
        auto s = snapshot(raw, first, previous);
        if (!(first ? raw.fighter1 : raw.fighter2).bufferedMovesCount) {
            auto cmd = kf::Command(choose(s, depth, history));
            checked(client.sendCommand(cmd, ++seq));
            if(panel){
                const char* labels[]={"MOVE","TURN_LEFT","TURN_RIGHT","HIT_MAIN","HIT_OFF"};
                cout<<s.turn<<" "<<s.a.hp<<" "<<s.b.hp<<" "<<labels[int(cmd)]<<endl;
            } else cout << s.turn << " " << kf::toString(cmd) << endl;
        }
        history.emplace_back(s.a.p, s.a.d);
        if (history.size() > 5)
            history.erase(history.begin());
        previous = move(s);
    }
    throw runtime_error("Match timeout");
}
} // namespace duel
