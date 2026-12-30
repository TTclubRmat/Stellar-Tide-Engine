// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "cover.h"
#include <functional>

namespace slide {
struct Search {
    const Grid& g;
    Board s;
    int lines[20]{};
    std::string moves;
    uint64_t nodes = 0, budget;
    bool exhausted = false, sparse = false;

    const Cover* cover;
    Cover::State projected{};
    explicit Search(const Grid& grid, const Cover* pdb = nullptr) : g(grid), cover(pdb) {}
    int init(const Board& start, uint64_t cap) {
        nodes = 0;
        budget = cap;
        exhausted = false;
        sparse = false;
        moves.clear();
        s = start;
        int h = g.md(s);
        for (int i = 0; i < 2 * g.n; i++) {
            lines[i] = g.conflict(s, i);
            h += 2 * lines[i];
        }
        return h;
    }
    bool dfs(int b, int prev, int h, int left) {
        if (!h)
            return true;
        if (sparse && h + g.approach(s, lines) > left)
            return false;
        if (nodes >= budget) {
            exhausted = true;
            return false;
        }
        if (!(nodes++ & 2047))
            checkpoint();
        int n = g.n;
        for (int d = 0; d < 4; d++) {
            int p = g.next[b][d];
            if (p < 0 || p == prev)
                continue;
            int t = s.a[p];
            int dist = h + g.dist[b][t] - g.dist[p][t];
            int line = d < 2 ? (t - 1) / n : n + (t - 1) % n;
            bool changes = d < 2 ? line == b / n || line == p / n : line == n + b % n || line == n + p % n;
            int old = lines[line];
            if (dist >= left && (!changes || !old))
                continue;
            s.a[b] = Byte(t);
            s.a[p] = 0;
            if (changes) {
                lines[line] = g.conflict(s, line);
                dist += 2 * (lines[line] - old);
            }
            Cover::Change x;
            if (dist < left && (!cover || cover->allowed(projected, x, t, p, b, left))) {
                if (cover)
                    cover->swap(projected, x, t);
                if (dfs(p, b, dist, left - 1)) {
                    moves += dirs[d];
                    return true;
                }
                if (cover)
                    cover->swap(projected, x, t);
            }
            s.a[p] = Byte(t);
            s.a[b] = 0;
            lines[line] = old;
            if (exhausted)
                break;
        }
        return false;
    }
    // Returns the proven lower bound; this remains valid on budget exhaustion.
    int prove(const Board& start, int upper, uint64_t cap) {
        int h = init(start, cap);
        int extra = g.n >= 5 ? g.approach(s, lines) : 0;
        sparse = extra > 0;
        int bound = h + extra;
        if (cover)
            bound = std::max(bound, cover->init(projected, start, g.m));
        for (; bound < upper; bound += 2) {
            if (dfs(s.b, -1, h, bound)) {
                std::reverse(moves.begin(), moves.end());
                return bound;
            }
            if (exhausted)
                break;
        }
        return bound;
    }
};

// An internal segment can be solved as another puzzle. Relabel the target
// square of each numbered tile, leaving the blank free to end anywhere.
inline std::string shorten(const Grid& g, const Board& start, std::string path, int span,
                           uint64_t per_window, int stride,
                           const std::function<void(const std::string&)>& report = {}) {
    Search search(g);
    Board from = start;
    for (int i = 0; i + 6 < int(path.size()); i += stride) {
        int length = std::min(span, int(path.size()) - i);
        auto to = from;
        g.replay(to, path.substr(i, length));
        Byte label[100]{};
        for (int j = 0; j < g.m; j++)
            if (to.a[j])
                label[to.a[j]] = Byte(j + 1);
        auto source = from;
        for (int j = 0; j < g.m; j++)
            source.a[j] = label[source.a[j]];
        int h = search.init(source, per_window);
        if (h < length && search.dfs(source.b, -1, h, length - 2)) {
            std::reverse(search.moves.begin(), search.moves.end());
            path.replace(i, length, search.moves);
            if (report)
                report(path);
        }
        g.replay(from, path.substr(i, stride));
    }
    return path;
}
} // namespace slide
