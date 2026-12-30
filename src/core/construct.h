// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "board.h"

namespace slide {
// Lock one row and one column at a time. Outside locked cells the anonymous
// tiles are interchangeable. BFS tracks just the blank and one or two labels.
// Each recorded abstract step lifts to the same blank move on the real board.
inline std::string construct(const Grid& g, Board s) {
    const int m = g.m, n = g.n;
    std::array<bool, 100> locked{};
    std::string result;
    std::vector<int> queue;
    std::vector<int> parent(m * m * m);
    auto place = [&](int a, int b) {
        auto find = [&](int target) {
            return int(std::find(s.a.begin(), s.a.begin() + m, target + 1) - s.a.begin());
        };
        int x = find(a), y = b < 0 ? 0 : find(b);
        bool pair = b >= 0;
        if (x != a || (pair && y != b)) {
            int root = (y * m + x) * m + s.b;
            std::fill_n(parent.begin(), pair ? m * m * m : m * m, -1);
            queue.clear();
            queue.push_back(root);
            parent[root] = root;
            int goal = -1;
            for (size_t i = 0; i < queue.size(); i++) {
                if (!(i & 4095))
                    checkpoint();
                int item = queue[i];
                int p = item % m, u = item / m % m, v = item / (m * m);
                if (u == a && (!pair || v == b)) {
                    goal = item;
                    break;
                }
                for (int q : g.next[p]) {
                    if (q < 0 || locked[q])
                        continue;
                    int code = ((pair && q == v ? p : v) * m + (q == u ? p : u)) * m + q;
                    if (parent[code] >= 0)
                        continue;
                    parent[code] = item;
                    queue.push_back(code);
                }
            }
            if (goal < 0)
                throw std::logic_error("unreachable subgoal");
            std::string moves;
            for (int i = goal; i != root; i = parent[i]) {
                const auto& row = g.next[parent[i] % m];
                moves += dirs[std::find(row, row + 4, i % m) - row];
            }
            std::reverse(moves.begin(), moves.end());
            g.replay(s, moves);
            result += moves;
        }
        locked[a] = true;
        if (pair)
            locked[b] = true;
    };
    for (int k = 0; k < n - 2; k++) {
        for (int i = k; i < n - 2; i++)
            place(k * n + i, -1);
        place(k * n + n - 2, k * n + n - 1);
        for (int i = k + 1; i < n - 2; i++)
            place(i * n + k, -1);
        place((n - 2) * n + k, (n - 1) * n + k);
    }
    // On a reachable 2x2, fixing the top two leaves only the blank to place.
    place(m - n - 2, m - n - 1);
    if (s.b != m - 1) {
        g.step(s, 3);
        result += 'R';
    }
    if (g.md(s))
        throw std::logic_error("construction failed");
    return result;
}
} // namespace slide
