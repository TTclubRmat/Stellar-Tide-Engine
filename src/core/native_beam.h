// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "board.h"
#include <type_traits>

namespace fourth {
using namespace slide;

struct Params {
    int width;
    float value, policy, memory, conflict, sparse, noise;
    bool prior;
    unsigned seed;
    bool transpose = false;
    float seconds = 0.f;
};

template <class Model> class NativeBeam {
    struct State {
        Board board;
        uint64_t key;
        int prev, md, lc;
        float value, history, logp[4];
    };
    struct Move {
        uint64_t key;
        int id, md, lc;
        float value, history, cost;
    };
    const Grid& g;
    Model model;
    std::vector<State> layer, next;
    std::vector<Move> options;
    std::vector<int> trace;
    std::vector<uint64_t> seen;

    static float noise(uint64_t hash, unsigned seed) {
        unsigned x = unsigned(hash >> 32) ^ seed;
        x ^= x >> 16;
        x *= 0x7feb352du;
        x ^= x >> 15;
        x *= 0x846ca68bu;
        x ^= x >> 16;
        return float(x) * 0x1p-32f;
    }
    std::string path(int depth, int row, int d, int width) const {
        std::string result(1, dirs[d]);
        while (depth) {
            int move = trace[--depth * width + row];
            row = move / 4;
            result += dirs[move % 4];
        }
        std::reverse(result.begin(), result.end());
        return result;
    }

  public:
    NativeBeam(const Grid& g, const std::string& file) : g(g), model(g, file) {}
    std::string solve(const Board& start, Params o, int limit) {
        int w = o.width, keep = w;
        const auto started = o.seconds ? Clock::now() : Clock::time_point{};
        auto checkpoint = started;
        double row_time = 0;
        int expanded = 0;
        layer.resize(w);
        next.resize(w);
        trace.resize(size_t(w) * limit);
        size_t mask = std::bit_ceil(unsigned(w * 256)) - 1;
        seen.assign(mask + 1, 0);
        auto& root = layer[0];
        root.board = start;
        root.prev = -1;
        root.md = g.md(start);
        root.lc = g.lower(start) - root.md;
        root.history = 0;
        // In a reversed search the one missing label identifies the goal hole.
        int goal = g.m * (g.m + 1) / 2 - 1 - std::accumulate(start.a.begin(), start.a.begin() + g.m, 0);
        root.key = 0;
        for (int i = 0; i < g.m; i++)
            if (start.a[i])
                root.key ^= g.key[i][start.a[i]];
        seen[root.key & mask] = root.key | 1;
        root.value = model.init(start, w, root.logp);
        int count = 1, best = root.md, stale = 0;
        for (int depth = 0; depth < limit; depth++) {
            slide::checkpoint();
            if (o.seconds > 0 && depth && !(depth % 8)) {
                // Only thin a slow beam. Keep the original trace stride and
                // storage so the surviving paths are still directly replayable.
                auto now = Clock::now();
                double elapsed = std::chrono::duration<double>(now - started).count();
                double recent = std::chrono::duration<double>(now - checkpoint).count() / expanded;
                row_time = row_time > 0 ? .55 * row_time + .45 * recent : recent;
                checkpoint = now;
                expanded = 0;
                const auto& x = layer[0];
                double left = x.md + std::clamp(x.value, 0.f, float(x.md + 32)) + 8.;
                double allowed = (o.seconds - elapsed) / (std::max(1e-10, row_time) * left);
                keep = int(std::clamp(allowed, double(std::max(1, w / 12)), double(w)));
            }
            expanded += count;
            if constexpr (requires { model.evaluate(layer, count); })
                model.evaluate(layer, count);
            options.clear();
            // Highly regular layouts can keep a beam circling a local minimum
            // of Manhattan distance. Temporarily allow larger detours.
            float escape = best > 3 * g.n ? std::clamp((stale - 5 * g.n) / 24.f, 0.f, 1.f) : 0.f;
            float value = o.value * (1.f + 1.8f * escape);
            float policy = o.policy + escape;
            for (int i = 0; i < count; i++) {
                auto& x = layer[i];
                int b = x.board.b;
                for (int d = 0; d < 4; d++) {
                    int p = g.next[b][d];
                    if (p < 0 || p == x.prev)
                        continue;
                    int t = x.board.a[p];
                    int md = x.md + g.dist[b][t] - g.dist[p][t];
                    if (!md)
                        return path(depth, i, d, w);
                    if (md + depth + 1 > limit)
                        continue;
                    uint64_t key = x.key ^ g.key[b][t] ^ g.key[p][t];
                    auto& slot = seen[key & mask];
                    if (slot == (key | 1))
                        continue;
                    slot = key | 1;
                    int lc = x.lc;
                    int line = d < 2 ? (t - 1) / g.n : g.n + (t - 1) % g.n;
                    bool change = d < 2 ? (line == b / g.n || line == p / g.n)
                                        : (line == g.n + b % g.n || line == g.n + p % g.n);
                    int old = change ? g.conflict(x.board, line) : 0;
                    x.board.a[b] = Byte(t);
                    x.board.a[p] = 0;
                    if (change)
                        lc += 2 * (g.conflict(x.board, line) - old);
                    float extra =
                        md < 8 * g.n ? 2 * o.sparse * std::popcount(g.empty_cuts(x.board, goal)) : 0;
                    x.board.a[b] = 0;
                    x.board.a[p] = Byte(t);
                    if (md + lc + depth + 1 > limit)
                        continue;
                    float h = x.value;
                    if (!o.prior)
                        h += model.delta(i, b, d, t);
                    float history = o.memory * x.history + x.logp[d];
                    float cost = md + value * h + o.conflict * lc - policy * history + extra;
                    if (o.prior)
                        cost -= .4f * (md - x.md);
                    options.push_back(
                        {key, 4 * i + d, md, lc, h, history, cost + o.noise * noise(key, o.seed)});
                }
            }
            if (options.empty())
                break;
            count = std::min(keep, int(options.size()));
            if (count < int(options.size())) {
                std::nth_element(options.begin(), options.begin() + count, options.end(),
                                 [](const auto& x, const auto& y) { return x.cost < y.cost; });
            }
            stale++;
            if (o.prior)
                for (int row = 0; row < count; row++) {
                    auto& c = options[row];
                    auto& x = layer[c.id / 4].board;
                    int d = c.id % 4;
                    c.value += model.delta(c.id / 4, x.b, d, x.a[g.next[x.b][d]]);
                }
            if constexpr (requires { model.plan(count, options); })
                model.plan(count, options);
            for (int row = 0; row < count; row++) {
                const auto& c = options[row];
                auto& y = next[row];
                y.board = layer[c.id / 4].board;
                y.prev = y.board.b;
                g.step(y.board, c.id % 4);
                y.key = c.key;
                y.md = c.md;
                y.lc = c.lc;
                y.history = c.history;
                y.value = c.value;
                int t = y.board.a[y.prev];
                if constexpr (requires { model.keep(row, c.id, y.prev, t, y.board.b, y.logp, y.board); })
                    model.keep(row, c.id, y.prev, t, y.board.b, y.logp, y.board);
                else
                    model.keep(row, c.id, y.prev, t, y.board.b, y.logp);
                trace[depth * w + row] = c.id;
                if (y.md < best) {
                    best = y.md;
                    stale = 0;
                }
            }
            model.advance();
            layer.swap(next);
            if (stale > 3 * g.m)
                break;
        }
        return {};
    }
};
} // namespace fourth
