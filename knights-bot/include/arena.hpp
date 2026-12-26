#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <queue>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>
namespace duel {
using namespace std;
enum Action { Move, Left, Right, Hit, Off, Wait };
enum Weapon { Sword, Spear, Bow };
enum Item { Shield, Hammer, Hook };
enum Bonus { Heart, Horse, Reverse, Ring, Tp, Bolt, Storm };
struct Point {
    int x = 0, y = 0;
    bool operator==(const Point &) const = default;
};
constexpr Point dirs[] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};
constexpr Point none{-100, -100};
Point shift(Point p, Point d, int n = 1) { return {p.x + d.x * n, p.y + d.y * n}; }
int dist(Point p, Point q) { return abs(p.x - q.x) + abs(p.y - q.y); }
double center(Point p) { return abs(p.x - 9.5) + abs(p.y - 9.5); }
int margin(Point p) { return min({p.x, p.y, 19 - p.x, 19 - p.y}); }
bool inside(Point p, int edge = 0) { return margin(p) >= edge; }
struct Fighter {
    Point p;
    int d = 0, w = 0, o = 0, hp = 3;
    bool horse = false, reverse = false, ring = false;
    Point push;
    int turns = 0;
    int stride() const { return (horse ? 2 : 1) * (reverse ? -1 : 1); }
};
struct Loot {
    Point p;
    int k, h;
};
struct State {
    Fighter a, b;
    int turn = 0, edge = 0;
    bool first = true;
    vector<Loot> loot;
    int storm = -1;
};
using History = vector<pair<Point, int>>;
pair<int, int> relative(const Fighter &f, Point p) {
    auto [x, y] = dirs[f.d];
    int u = p.x - f.p.x, v = p.y - f.p.y;
    return {x * u + y * v, abs(x * v - y * u)};
}
bool aims(const Fighter &f, Point p, Point enemy = none) {
    auto [front, side] = relative(f, p);
    if (f.w == Sword)
        return front == 1 && side <= 1;
    if (f.w == Spear)
        return !side && (front == 1 || front == 2);
    int x = p.x - f.p.x, y = p.y - f.p.y;
    if ((x && y) || abs(x + y) < 3 || abs(x + y) > 4)
        return false;
    if (enemy == none || enemy == p)
        return true;
    int u = enemy.x - f.p.x, v = enemy.y - f.p.y;
    return (x * u > 0 && abs(u) >= abs(v)) || (y * v > 0 && abs(v) > abs(u));
}
Point destination(Fighter f, Point enemy) {
    auto p = shift(f.p, dirs[f.d], f.stride());
    if (f.horse && p == enemy)
        p = shift(p, dirs[f.d], f.stride() / 2);
    return inside(p) && p != enemy ? p : f.p;
}
Point displace(Point p, Point d, int n, Point block = none) {
    while (n--) {
        auto q = shift(p, d);
        if (!inside(q) || q == block)
            break;
        p = q;
    }
    return p;
}
void tool(Fighter f, Fighter &g, vector<Loot> &loot) {
    if (f.o == Shield)
        return;
    auto d = dirs[f.d];
    for (int i = 1; i <= (f.o == Hammer ? 1 : 5); ++i) {
        auto p = shift(f.p, d, i);
        auto at = [&](Point q) {
            return find_if(loot.begin(), loot.end(), [&](auto l) { return l.p == q; });
        };
        if (p != g.p && at(p) == loot.end())
            continue;
        auto q = f.o == Hammer ? displace(p, d, 2) : shift(f.p, d, i <= 2 ? -1 : i - 2);
        if (inside(q)) {
            if (p == g.p)
                g.p = q;
            else if (q != g.p && at(q) == loot.end())
                at(p)->p = q;
        }
        break;
    }
}
// Resolve simultaneous movement first, then pickups, tools, hits and shrinking.
State step(State s, int a, int b) {
    ++s.turn;
    s.edge += s.turn % 5 == 0;
    Fighter *fs[] = {&s.a, &s.b};
    int cmd[] = {a, b};
    for (int i : {0, 1})
        fs[i]->d = (fs[i]->d + (cmd[i] == Right) - (cmd[i] == Left) + 4) % 4;
    auto p = a == Move ? destination(s.a, s.b.p) : s.a.p;
    auto q = b == Move ? destination(s.b, s.a.p) : s.b.p;
    if (p != q) {
        s.a.p = p;
        s.b.p = q;
    }
    int dmg[] = {s.storm == s.turn, s.storm == s.turn};
    bool swapPos = false;
    erase_if(s.loot, [&](Loot l) {
        int i = l.p == s.a.p ? 0 : 1;
        auto &f = *fs[i];
        if (f.p != l.p)
            return false;
        switch (l.k) {
        case Heart:
            ++f.hp;
            break;
        case Horse:
            f.horse = true;
            break;
        case Reverse:
            f.reverse = true;
            break;
        case Ring:
            f.ring = true;
            break;
        case Tp:
            swapPos = true;
            break;
        case Bolt:
            ++dmg[1 - i];
            break;
        case Storm:
            ++dmg[0];
            ++dmg[1];
            s.storm = s.turn + 5;
            break;
        }
        return true;
    });
    if (swapPos)
        swap(s.a.p, s.b.p);
    if (s.a.hp > dmg[0] && s.b.hp > dmg[1]) {
        for (int i : {int(!s.first), int(s.first)})
            if (cmd[i] == Off)
                tool(*fs[i], *fs[1 - i], s.loot);
        for (int i : {0, 1})
            if (cmd[i] == Hit) {
                auto f = *fs[i], g = *fs[1 - i];
                if (!(cmd[1 - i] == Off && g.o == Shield && relative(g, f.p).first > 0) && aims(f, g.p))
                    ++dmg[1 - i];
                for (auto &l : s.loot)
                    l.h -= aims(f, l.p, g.p);
            }
    }
    for (int i : {0, 1}) {
        auto &f = *fs[i];
        if (f.turns) {
            f.p = displace(f.p, f.push, 1, fs[1 - i]->p);
            --f.turns;
        }
    }
    for (int i : {0, 1}) {
        auto f = *fs[i];
        auto &g = *fs[1 - i];
        if (!f.ring || f.hp <= dmg[i])
            continue;
        auto delta = [&](Point v) { return Point{v.x - f.p.x, v.y - f.p.y}; };
        auto adjacent = [](Point d) { return max(abs(d.x), abs(d.y)) == 1; };
        if (adjacent(delta(g.p))) {
            g.push = delta(g.p);
            g.turns = 2;
        }
        for (auto &l : s.loot)
            if (adjacent(delta(l.p)))
                l.p = displace(l.p, delta(l.p), 1, g.p);
    }
    for (int i : {0, 1})
        fs[i]->hp = max(0, fs[i]->hp - dmg[i] - !inside(fs[i]->p, s.edge));
    for (auto &l : s.loot)
        l.h -= !inside(l.p, s.edge);
    erase_if(s.loot, [](Loot l) { return l.h <= 0; });
    return s;
}
} // namespace duel
