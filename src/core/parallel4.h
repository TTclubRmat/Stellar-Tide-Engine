// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "board.h"
#include <atomic>
#include <thread>

namespace slide {
// Split only costly IDA* iterations. The small and large pattern tables
// are immutable, and each worker keeps its own incremental positions.
struct Prefix4 {
    Board board;
    int prev;
    unsigned moves;
    static constexpr int length = 9;
};

inline void prefixes4(const Grid& g, std::vector<Prefix4>& out, const Board& board, int prev = -1,
                      int depth = 0, unsigned moves = 0) {
    if (depth == Prefix4::length) {
        out.push_back({board, prev, moves});
        return;
    }
    for (int d = 0; d < 4; d++) {
        int p = g.next[board.b][d];
        if (p < 0 || p == prev)
            continue;
        auto next = board;
        g.step(next, d);
        prefixes4(g, out, next, board.b, depth + 1, moves * 4 + d);
    }
}

template <class Engine> std::string solve4(Engine& engine, const Board& start) {
    engine.nodes = 0;
    engine.path.clear();
    std::vector<Prefix4> tasks;
    for (int bound = engine.init(start);; bound += 2) {
        if (engine.nodes < 20000 || bound < Prefix4::length) {
            if (!engine.dfs(start.b, -1, bound))
                continue;
        } else {
            // Shorter lengths have been excluded. Every remaining solution
            // has a non-backtracking prefix in this list.
            if (tasks.empty())
                prefixes4(engine.g, tasks, start);
            std::atomic<size_t> next{0};
            std::atomic<bool> found{false};
            std::atomic<uint64_t> total{0};
            auto worker = [&]() {
                Engine local(engine.db, engine.g);
                while (!found.load(std::memory_order_relaxed)) {
                    auto i = next.fetch_add(1, std::memory_order_relaxed);
                    if (i >= tasks.size())
                        break;
                    const auto& task = tasks[i];
                    int left = bound - Prefix4::length;
                    if (local.init(task.board) > left || !local.dfs(task.board.b, task.prev, left))
                        continue;
                    if (!found.exchange(true)) {
                        engine.path = local.path;
                        for (int j = 0; j < Prefix4::length; j++)
                            engine.path += dirs[(task.moves >> (2 * j)) & 3];
                    }
                    break;
                }
                total.fetch_add(local.nodes, std::memory_order_relaxed);
            };
            unsigned count = std::min(16u, std::thread::hardware_concurrency());
            std::vector<std::jthread> pool;
            for (unsigned i = 1; i < count; i++)
                pool.emplace_back(worker);
            worker();
            pool.clear();
            engine.nodes += total;
            if (!found)
                continue;
        }
        std::reverse(engine.path.begin(), engine.path.end());
        return engine.path;
    }
}
} // namespace slide
