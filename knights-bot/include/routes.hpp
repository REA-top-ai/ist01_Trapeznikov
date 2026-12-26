#pragma once
#include "arena.hpp"
namespace duel {
int priority(int k) {
    constexpr int values[] = {91, 28, 0, 25, 0, 96, 0};
    return values[k];
}
int lane(Point p, Point q) {
    int x = abs(p.x - q.x), y = abs(p.y - q.y);
    if (x > y)
        swap(x, y);
    return x + max({0, 3 - y, y - 4});
}
struct Node {
    Point p;
    int d, first = -1;
};
int heading(int d, int a) { return (d + 4 + (a == Right) - (a == Left)) % 4; }
vector<pair<int, int>> routes(const State &s, Fighter f, Point block) {
    vector<pair<int, int>> result(s.loot.size(), {99, -1});
    bool seen[20][20][4] = {};
    seen[f.p.x][f.p.y][f.d] = true;
    vector<Node> wave{{f.p, f.d}};
    for (int t = 1; t <= 22 && !wave.empty(); t++) {
        vector<Node> next;
        for (auto [p, d, first] : wave)
            for (int a : {Move, Right, Left}) {
                auto q = a == Move ? shift(p, dirs[d], f.stride()) : p;
                if (q == block && f.horse)
                    q = shift(q, dirs[d], f.stride() / 2 * 3);
                int h = heading(d, a);
                if (q == block || !inside(q, s.edge + (s.turn % 5 + t) / 5) || seen[q.x][q.y][h])
                    continue;
                seen[q.x][q.y][h] = true;
                int start = first < 0 ? a : first;
                bool stop = false;
                for (size_t i = 0; i < s.loot.size(); ++i)
                    if (s.loot[i].p == q) {
                        stop = true;
                        if (priority(s.loot[i].k) && result[i].first == 99)
                            result[i] = {t, start};
                    }
                if (!stop)
                    next.push_back({q, h, start});
            }
        wave = move(next);
    }
    return result;
}
int bonusRoute(const State &s) {
    if (none_of(s.loot.begin(), s.loot.end(), [](Loot l) { return priority(l.k); }))
        return -1;
    auto own = routes(s, s.a, s.b.p), other = routes(s, s.b, s.a.p);
    double best = 0;
    int choice = -1;
    for (size_t i = 0; i < s.loot.size(); i++) {
        auto [eta, a] = own[i];
        int rival = other[i].first;
        if (a < 0 || eta > rival + 1)
            continue;
        auto l = s.loot[i];
        double score = priority(l.k) - 3 * (eta + center(l.p) - center(s.a.p)) -
                       9 * max(0, eta - rival) + 10 * (s.a.w == Bow && l.k == Heart);
        if (score > best) {
            best = score;
            choice = a;
        }
    }
    return choice;
}
array<int, 5> intercept(const State &s) {
    array<int, 5> value{};
    auto f = s.a, g = s.b;
    if (s.edge >= 8 || f.horse || g.horse || f.reverse || g.reverse || relative(g, f.p).first < 3 ||
        aims(f, g.p))
        return value;
    vector<Node> wave{{f.p, f.d}};
    auto target = g.p;
    for (int t = 1; t <= 3; t++) {
        target = shift(target, dirs[g.d]);
        int bound = s.edge + (s.turn % 5 + t) / 5;
        if (!inside(target, bound))
            break;
        vector<Node> next;
        for (auto [p, d, first] : wave)
            for (int a : {Move, Left, Right}) {
                auto q = a == Move ? shift(p, dirs[d]) : p;
                if (!inside(q, bound) || q == target || q == g.p)
                    continue;
                int start = first < 0 ? a : first;
                if (!lane(q, target) && !value[start])
                    value[start] = t == 1 ? 68 : t == 2 ? 58 : 50;
                next.push_back({q, heading(d, a), start});
            }
        wave = move(next);
    }
    return value;
}
int escape(Fighter f, int edge) {
    if (inside(f.p, edge))
        return 0;
    if (edge >= 10)
        return 6;
    static unsigned char cache[20][20][4][4][10]{};
    auto &cached = cache[f.p.x][f.p.y][f.d][2 * f.horse + f.reverse][edge];
    if (cached)
        return cached;
    vector<Node> wave{{f.p, f.d}};
    for (int t = 1; t <= 5; t++) {
        vector<Node> next;
        for (auto [p, d, _] : wave)
            for (int a : {Move, Right, Left}) {
                auto q = a == Move ? shift(p, dirs[d], f.stride()) : p;
                if (inside(q, edge))
                    return cached = t;
                if (inside(q))
                    next.push_back({q, heading(d, a)});
            }
        wave = move(next);
    }
    return cached = 6;
}
} // namespace duel
