// Knights Fight V3. The decision engine has no network or Python dependencies.
#include "include/routes.hpp"
namespace duel {
vector<int> actions(Fighter f, Fighter g, const vector<Loot> &loot) {
    vector<int> result{Left, Right};
    if (destination(f, g.p) != f.p)
        result.push_back(Move);
    auto next = destination(g, f.p);
    bool hit = aims(f, g.p) || aims(f, next);
    auto reachable = [&](Point p) {
        auto [front, side] = relative(f, p);
        return side == 0 && front >= 1 && front <= (f.o == Hammer ? 1 : 5);
    };
    bool off = reachable(g.p) || reachable(next);
    for (auto l : loot) {
        hit |= aims(f, l.p, g.p);
        off |= reachable(l.p);
    }
    if (hit)
        result.push_back(Hit);
    if (f.o == Shield)
        off = aims(g, f.p) && relative(f, g.p).first > 0;
    if (off)
        result.push_back(Off);
    return result;
}

int weaponPlan(Fighter f, Fighter g) {
    auto [front, side] = relative(f, g.p);
    int gap = abs(front) + side;
    if (f.w == Sword)
        return -4 * max(0, gap - 2) + 9 * (front > 0) - 3 * side + 10 * (front == 1 && side == 1) +
               7 * (gap <= 2 && relative(g, f.p).first <= 0) + 6 * (front == 0 && side == 1);
    if (f.w == Spear)
        return -6 * abs(gap - 2) + 13 * (front > 0) - 6 * side + 20 * (front == 2 && !side) +
               5 * (!front && side >= 1 && side <= 2) - 6 * (front == 1 && !side && aims(g, f.p));
    auto future = destination(g, f.p);
    int now = lane(f.p, g.p), soon = lane(f.p, future);
    return -12 * now - 8 * soon + 20 * (!soon) + 8 * (now && !lane(destination(f, g.p), future));
}

double position(Fighter f, Fighter g, const State &s) {
    int m = margin(f.p) - s.edge, d = dist(f.p, g.p), phase = s.turn % 5;
    double score = 100 * f.hp + 10 * f.horse + 7 * f.ring - (d > 6 ? 3.4 : 1.7) * center(f.p);
    if (m <= 0)
        score -= m == 0 ? 12 + phase * 6 : 85 - 22 * m;
    if (d > 6 || m <= 0) {
        auto [front, side] = relative(f, {f.p.x < 10 ? 9 : 10, f.p.y < 10 ? 9 : 10});
        if (f.reverse)
            front = -front;
        score -= (m <= 0 ? 8 : 3) * (front > 0 ? 0 : side ? 1 : 2);
    }
    for (auto l : s.loot) {
        auto [front, side] = relative(f, l.p);
        if (f.reverse)
            front = -front;
        if (f.horse && (front % 2 || side % 2))
            continue;
        int eta =
            (abs(front) + side) / (f.horse ? 2 : 1) + (side != 0) + (front < 0 ? (side ? 1 : 2) : 0);
        if (inside(l.p, s.edge + (phase + eta + 2) / 5))
            score += max(0, priority(l.k) - 10 * eta) * (dist(g.p, l.p) + 1 < eta ? .5 : 1.);
    }
    if (d <= 7)
        score -= 2.5 * center(f.p) + 3 * max(0, 2 - m);
    if (aims(f, g.p)) {
        score += g.o == Shield && relative(g, f.p).first > 0 ? 21 : 47;
        score += 18 * aims(f, destination(g, f.p));
    }
    if (d <= 7) {
        score += weaponPlan(f, g);
        auto [front, side] = relative(f, g.p);
        if (f.o == Hook && !side && front >= 1 && front <= 5)
            score += 7;
    }
    if (s.edge < 9) {
        int n = escape(f, s.edge + 1), left = 5 - phase;
        score -= 3 * n + 9 * (n == left) + 52 * max(0, n - left);
    }
    return score;
}
double evaluate(const State &s) {
    if (!s.a.hp || !s.b.hp)
        return (10000 - s.turn) * ((s.a.hp > 0) - (s.b.hp > 0));
    return position(s.a, s.b, s) - position(s.b, s.a, s);
}

double bias(const State &s, int a, const History &history) {
    auto f = s.a, g = s.b;
    int score = 0, dir = heading(f.d, a);
    auto [front, side] = relative(f, g.p);
    if (!history.empty() && s.edge < 9) {
        auto next = f;
        next.d = dir;
        if (a == Move)
            next.p = destination(f, g.p);
        int slack = 4 - s.turn % 5 - escape(next, s.edge + 1);
        if (slack < 0)
            score -= 95 * min(-slack, 2);
        else if (!slack && !inside(next.p, s.edge + 1))
            score -= 12;
        if (f.w == Spear && a == Move && !f.reverse && dist(next.p, g.p) > dist(f.p, g.p) &&
            inside(f.p, s.edge + 1))
            score -= 9;
    }
    if (a == Left || a == Right) {
        score -= 16 * count(history.begin(), history.end(), pair{f.p, dir});
        int n = history.size();
        if (n >= 2 && history[n - 1].first == f.p && history[n - 2].first == f.p)
            score -= 65 + 25 * (n >= 3 && history[n - 3].first == f.p);
    }
    if (f.w == Spear && a == Move && !f.reverse && front > 0 && dist(f.p, g.p) > 2)
        score += 10;
    if (f.w == Bow && f.o == Shield && s.edge >= 8 && inside(f.p, 9)) {
        if (a == Off)
            score += 28;
        if ((a == Left || a == Right) && front > 0)
            score -= 16;
    }
    if (!history.empty() && f.w == Bow)
        score += intercept(s)[a];
    if (a == Hit) {
        if (f.w == Spear && front == 2 && !side)
            score += g.o == Shield ? 6 : 17;
        if (f.w == Bow)
            score += 18 * aims(f, g.p) + 11 * aims(f, destination(g, f.p));
        if (f.w == Sword && aims(f, g.p))
            score += 9;
    }
    return score;
}

struct Limit {};
struct Search {
    chrono::steady_clock::time_point deadline = chrono::steady_clock::now() + chrono::milliseconds(120);
    int nodes = 0, limit = 3200;
    State advance(const State &s, int a, int b) {
        if (nodes >= limit || chrono::steady_clock::now() >= deadline)
            throw Limit{};
        ++nodes;
        return step(s, a, b);
    }
    vector<pair<double, int>> replies(const State &s) {
        auto list = actions(s.b, s.a, s.loot);
        list.push_back(Wait);
        vector<pair<double, int>> weights;
        double peak = -1e30;
        for (auto b : list) {
            double v = -evaluate(advance(s, Wait, b));
            weights.emplace_back(v, b);
            peak = max(peak, v);
        }
        for (auto &[w, b] : weights) {
            double delta = (peak - w) / 5;
            w = (b == Wait ? .4 : 1.) / (1 + delta * delta);
        }
        return weights;
    }
    using Scores = vector<pair<double, int>>;
    Scores search(const State &s, int depth, const History &history = {}) {
        auto responses = replies(s);
        Scores scores;
        for (int a : actions(s.a, s.b, s.loot)) {
            double worst = 1e30, total = 0, sum = 0, weight = 0;
            for (auto [w, b] : responses) {
                auto next = advance(s, a, b);
                double v = evaluate(next);
                if (next.a.hp && next.b.hp) {
                    if (depth > 1)
                        v = .18 * v + .82 * search(next, depth - 1).front().first;
                    if (s.a.w == Bow)
                        v += 12 * aims(next.a, next.b.p) - (s.edge >= 7 ? 8 : 3) * center(next.a.p);
                }
                worst = min(worst, v);
                sum += v;
                total += w * v;
                weight += w;
            }
            scores.emplace_back(.44 * worst + .46 * (total / weight) + .10 * sum / responses.size() +
                                    bias(s, a, history),
                                a);
        }
        stable_sort(scores.begin(), scores.end(), [](auto l, auto r) { return l.first > r.first; });
        return scores;
    }

    // Keep the last complete layer if the next one exceeds the time or node budget.
    int decide(const State &s, int depth, const History &history) {
        int best = aims(s.a, s.b.p) ? Hit : destination(s.a, s.b.p) != s.a.p ? Move : Left;
        try {
            Scores scores;
            if (depth <= 3)
                limit = 100000;
            for (int d = 1; d <= min(3, depth > 3 ? 2 : depth); d++) {
                scores = search(s, d, history);
                best = scores.front().second;
            }
            if (depth <= 3)
                return best;
            auto rivals = replies(s);
            sort(rivals.rbegin(), rivals.rend());
            if (scores.size() > 3)
                scores.resize(3);
            vector<array<State, 2>> paths;
            for (auto [_, a] : scores)
                paths.push_back({advance(s, a, rivals[0].second), advance(s, a, rivals[1].second)});
            double adjustment[3] = {};
            for (int t = 2; t <= depth; t++) {
                double peak = -1e30;
                int choice = best;
                bool active = false;
                for (size_t i = 0; i < paths.size(); i++) {
                    double values[2];
                    for (int j : {0, 1}) {
                        auto &pos = paths[i][j];
                        if (pos.a.hp && pos.b.hp) {
                            active = true;
                            auto flipped = pos;
                            swap(flipped.a, flipped.b);
                            flipped.first = !flipped.first;
                            auto own = search(pos, 1).front().second;
                            auto enemy = search(flipped, 1).front().second;
                            pos = advance(pos, own, enemy);
                        }
                        values[j] = clamp(evaluate(pos), -350., 350.);
                    }
                    if (t > 2) {
                        adjustment[i] = .7 * adjustment[i] + .3 * (.5 * min(values[0], values[1]) +
                                                                   .25 * (values[0] + values[1]));
                        double v = scores[i].first + .24 * adjustment[i];
                        if (v > peak) {
                            peak = v;
                            choice = scores[i].second;
                        }
                    }
                }
                if (!active)
                    break;
                best = choice;
            }
        } catch (const Limit &) {
        }
        return best;
    }
};

int choose(const State &s, int depth = 2, const History &history = {}) {
    if (depth < 1 || depth > 10)
        throw invalid_argument("depth must be 1..10");
    auto f = s.a, g = s.b;
    int gap = dist(f.p, g.p);
    if (s.edge >= 9 && f.w == Bow && f.o == Shield && inside(f.p, 9) && inside(g.p, 9) &&
        relative(f, g.p).first > 0)
        return Off;
    if (depth > 3 && (gap <= 7 || f.turns))
        return Search{}.decide(s, depth, history);
    if (gap > (g.w != Bow && !g.horse ? 5 : 7) && !f.turns && depth > 1 &&
        find(history.begin(), history.end(), pair{f.p, f.d}) == history.end() && !aims(g, f.p) &&
        !aims(f, g.p)) {
        int a = bonusRoute(s);
        if (a >= 0) {
            auto next = step(s, a, Wait);
            if (inside(next.a.p, next.edge) && escape(next.a, next.edge + 1) <= 5 - next.turn % 5)
                return a;
        }
    }
    if (gap > 7 && !f.turns) {
        if (depth > 1 && f.w == Bow && !f.reverse && !f.horse && s.turn < 10 && margin(f.p) <= 2 &&
            max(min(f.p.x, 19 - f.p.x), min(f.p.y, 19 - f.p.y)) == 7) {
            auto inward = [&](int a) {
                auto d = dirs[heading(f.d, a)];
                return d.x * (9.5 - f.p.x) + d.y * (9.5 - f.p.y);
            };
            int best = Move;
            for (int a : {Left, Right})
                if (inward(a) > inward(best))
                    best = a;
            return best;
        }
        if (f.w == Bow && gap <= 10) {
            auto values = intercept(s);
            auto it = max_element(values.begin(), values.end());
            if (*it)
                return int(it - values.begin());
        }
        State plain = s;
        plain.loot.clear();
        int best = Move;
        double peak = -1e30;
        for (int a : {Move, Left, Right}) {
            double v = evaluate(step(plain, a, Wait)) - 10 * (a == Move && destination(f, g.p) == f.p);
            if (v > peak) {
                peak = v;
                best = a;
            }
        }
        return best;
    }
    if (depth == 2 &&
        (s.edge >= 7 || min(f.hp, g.hp) == 1 || (gap <= 4 && (s.turn % 5 >= 3 || aims(f, g.p)))))
        depth = 3;
    return Search{}.decide(s, depth, history);
}
} // namespace duel
#include "include/cli.hpp"
