#pragma once
#ifdef KF_ONLINE
#include "online.hpp"
#endif
namespace duel {
int verify(const string &path) {
    ifstream in(path);
    int total = 0, bad = 0;
    int expected, n;
    while (in >> expected) {
        State s;
        in >> s.turn >> s.edge >> s.first >> n;
        for (auto f : {&s.a, &s.b})
            in >> f->p.x >> f->p.y >> f->d >> f->w >> f->o >> f->hp >> f->horse >> f->reverse >>
                f->ring;
        s.loot.resize(n);
        for (auto &l : s.loot)
            in >> l.p.x >> l.p.y >> l.k >> l.h;
        in >> n;
        History h(n);
        for (auto &[p, d] : h)
            in >> p.x >> p.y >> d;
        if (!in)
            throw runtime_error("invalid test input");
        int actual = choose(s, 2, h);
        ++total;
        if (actual != expected) {
            if (++bad <= 5)
                cerr << total << " expected " << expected << " got " << actual << '\n';
        }
    }
    cout << "V3: " << total - bad << "/" << total << " decisions match\n";
    return !total || bad;
}
int demo(int depth) {
    State s;
    s.a.p = {1, 1};
    s.a.d = 1;
    s.a.w = Spear;
    s.b.p = {18, 18};
    s.b.d = 3;
    History h;
    while (s.a.hp && s.b.hp && s.turn < 60) {
        int a = choose(s, depth, h);
        auto other = s;
        swap(other.a, other.b);
        other.first = false;
        int b = choose(other, 1);
        h.emplace_back(s.a.p, s.a.d);
        if (h.size() > 5)
            h.erase(h.begin());
        s = step(s, a, b);
    }
    cout << "V3 demo: " << s.turn << " turns, HP " << s.a.hp << ":" << s.b.hp << '\n';
    return s.a.hp && s.b.hp;
}
} // namespace duel
int main(int argc, char **argv) {
    try {
        std::string mode = argc > 1 ? argv[1] : "demo";
        if (mode == "verify" && argc == 3)
            return duel::verify(argv[2]);
        if (mode == "demo")
            return duel::demo(argc > 2 ? std::stoi(argv[2]) : 2);
#ifdef KF_ONLINE
        return duel::online(argc, argv);
#else
        throw std::runtime_error("Online commands require the Linux SDK build");
#endif
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
