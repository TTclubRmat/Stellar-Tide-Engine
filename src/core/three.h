// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "board.h"

namespace fourth {
using namespace slide;

// A three-cycle with the blank already home. Move the three marked tiles
// and blank into a 2x2 square, turn it once, then undo the approach path.
// All unmarked tiles return to their original places. This minimizes the
// approach cost within this construction, not the original puzzle distance.
class ThreeCycle {
    struct State {
        Byte b, x, y, z;
        int rank(int m) const { return (x + y * (y - 1) / 2 + z * (z - 1) * (z - 2) / 6) * m + b; }
        State step(int p) const {
            auto s = *this;
            if (p == x)
                s.x = b;
            if (p == y)
                s.y = b;
            if (p == z)
                s.z = b;
            s.b = Byte(p);
            if (s.x > s.y)
                std::swap(s.x, s.y);
            if (s.y > s.z)
                std::swap(s.y, s.z);
            if (s.x > s.y)
                std::swap(s.x, s.y);
            return s;
        }
    };
    const Grid& g;
    std::vector<Byte> dist;
    int key(int b, int x, int y) const { return (b * g.m + std::min(x, y)) * g.m + std::max(x, y); }
    int lower(State s) const {
        return std::max({dist[key(s.b, s.x, s.y)], dist[key(s.b, s.x, s.z)], dist[key(s.b, s.y, s.z)]});
    }
    // Each of the three two-tile relaxations is a small reverse BFS.
    void pairs() {
        dist.assign(g.m * g.m * g.m, 255);
        std::vector<int> q;
        auto push = [&](int i, int depth) {
            if (dist[i] == 255) {
                dist[i] = Byte(depth);
                q.push_back(i);
            }
        };
        for (int a = 0; a < g.m; a++)
            if (a % g.n != g.n - 1 && a / g.n != g.n - 1) {
                int cell[] = {a, a + 1, a + g.n, a + g.n + 1};
                for (int b : cell)
                    for (int x : cell)
                        for (int y : cell)
                            if (b != x && b != y && x < y)
                                push(key(b, x, y), 0);
            }
        for (size_t row = 0; row < q.size(); row++) {
            if (!(row & 4095))
                checkpoint();
            int i = q[row], b = i / g.m / g.m, x = i / g.m % g.m, y = i % g.m;
            for (int p : g.next[b])
                if (p >= 0)
                    push(key(p, p == x ? b : x, p == y ? b : y), dist[i] + 1);
        }
    }
    std::string search(const Board& s, State start) {
        struct Node {
            State state;
            int depth, d;
        };
        pairs();
        std::vector<Byte> prev(g.m * g.m * (g.m - 1) * (g.m - 2) / 6, 255);
        int bound = lower(start);
        std::vector<std::vector<Node>> queue(bound + 1);
        queue[bound].push_back({start, 0, 4});
        // Consistency of the maximum permits closing each state on removal.
        for (; bound < int(queue.size()); bound++) {
            while (!queue[bound].empty()) {
                checkpoint();
                Node u = queue[bound].back();
                queue[bound].pop_back();
                State a = u.state;
                auto& parent = prev[a.rank(g.m)];
                if (parent != 255)
                    continue;
                parent = Byte(u.d);
                if (u.depth == bound) {
                    int horizontal =
                        (a.x % g.n > a.b % g.n || a.y % g.n > a.b % g.n || a.z % g.n > a.b % g.n) ? 3 : 2;
                    int vertical = (a.z / g.n > a.b / g.n) ? 1 : 0;
                    std::string prefix, tail;
                    for (int d = parent; d != 4; d = prev[a.rank(g.m)]) {
                        prefix += dirs[d];
                        tail += dirs[d ^ 1];
                        a = a.step(g.next[a.b][d ^ 1]);
                    }
                    std::reverse(prefix.begin(), prefix.end());
                    for (int turn = 0; turn < 2; turn++) {
                        std::string moves = prefix;
                        for (int k : {horizontal, vertical, horizontal ^ 1, vertical ^ 1})
                            moves += dirs[k];
                        moves += tail;
                        auto x = s;
                        g.replay(x, moves);
                        if (!g.md(x))
                            return moves;
                        std::swap(horizontal, vertical);
                    }
                    throw std::logic_error("invalid three-cycle");
                }
                for (int d = 0; d < 4; d++) {
                    int p = g.next[a.b][d];
                    if (p < 0 || (u.d ^ 1) == d)
                        continue;
                    auto v = a.step(p);
                    if (prev[v.rank(g.m)] != 255)
                        continue;
                    int f = u.depth + 1 + lower(v);
                    if (f >= int(queue.size()))
                        queue.resize(f + 1);
                    queue[f].push_back({v, u.depth + 1, d});
                }
            }
        }
        throw std::logic_error("unreachable three-cycle");
    }

  public:
    explicit ThreeCycle(const Grid& grid) : g(grid) {}
    std::string candidate(const Board& s) {
        if (s.b != g.m - 1)
            return {};
        Byte t[3];
        int count = 0;
        for (int i = 0; i < g.m - 1; i++)
            if (s.a[i] != i + 1) {
                if (count == 3)
                    return {};
                t[count++] = Byte(i);
            }
        if (count != 3)
            return {};
        return search(s, {Byte(s.b), t[0], t[1], t[2]});
    }
};
} // namespace fourth
