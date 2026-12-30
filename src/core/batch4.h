// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "exact.h"
#if defined(_MSC_VER)
#include <intrin.h>
#endif
namespace fourth {

// Explore a short stack in groups. Multiple independent random table
// lookups can be in flight while the CPU computes the next children.
// The other disjoint pattern's two blank positions remain connected, so
// moving a tile requires updating one pattern per orientation.
template <int B, bool Seen> struct Batch4 {
    const Region4& db;
    const Grid& g;
    uint64_t nodes = 0;
    std::string path;
    struct Compressed {
        uint16_t mask, perm;
        Compressed& operator=(RegionPattern::Position p) {
            mask = uint16_t(p.mask);
            perm = uint16_t(p.perm);
            return *this;
        }
        operator RegionPattern::Position() const { return {mask, perm}; }
    };
    struct Node {
        uint64_t tiles, moves[3];
        Compressed pos[4];
        Byte cost[4];
        int b, prev, left;
    } root;
    struct Draft {
        const Node* origin;
        const Byte *a, *c;
        Compressed u, v;
        int p, d, i, j;
    };
    struct Hit {
        uint64_t key;
        int left;
    };
    std::vector<Hit> seen;
    std::vector<Node> pending;
    static int tr(int p) { return p % 4 * 4 + p / 4; }
    Batch4(const Region4& db, const Grid& g) : db(db), g(g) {
        pending.reserve(256 * B);
        if (Seen)
            seen.resize(16384);
    }
    int init(const Board& s) {
        root.tiles = 0;
        for (int p = 0; p < 16; p++)
            root.tiles |= uint64_t(s.a[p]) << (p * 4);
        for (int j = 0; j < 4; j++) {
            root.pos[j] = db.pattern(j).encode(s, j >= 2);
            root.cost[j] = db.pattern(j).value(root.pos[j], j >= 2 ? tr(s.b) : s.b, 0);
        }
        return std::max(root.cost[0] + root.cost[1], root.cost[2] + root.cost[3]);
    }
    bool dfs(int b, int prev, int left) {
        root.b = b;
        root.prev = prev;
        root.left = left;
        std::fill_n(root.moves, 3, 0);
        pending.clear();
        if (Seen)
            std::fill(seen.begin(), seen.end(), Hit{});
        pending.push_back(root);
        Draft next[4 * B];
        Node from[B];
        while (!pending.empty()) {
            int num = std::min(int(pending.size()), B);
            auto first = pending.size() - num;
            std::copy_n(pending.data() + first, num, from);
            pending.resize(first);
            nodes += num;
            int generated = 0;
            for (int r = 0; r < num; r++) {
                auto& x = from[r];
                if (!x.cost[0] && !x.cost[1]) {
                    for (int t = left - x.left - 1; t >= 0; t--)
                        path += dirs[(x.moves[t / 32] >> (2 * (t % 32))) & 3];
                    return true;
                }
                if (Seen) {
                    auto& slot = seen[(x.tiles * 0x9e3779b97f4a7c15ULL) >> 50];
                    if (slot.key == x.tiles && slot.left >= x.left)
                        continue;
                    slot = {x.tiles, x.left};
                }
                int blank = x.b;
                for (int d = 0; d < 4; d++) {
                    int p = g.next[blank][d];
                    if (p < 0 || p == x.prev)
                        continue;
                    int t = int(x.tiles >> (p * 4) & 15) - 1;
                    int i = t / 8, j = 2 + t % 4 / 2;
                    auto u = db.pattern(i).move(x.pos[i], p, blank);
                    auto v = db.pattern(j).move(x.pos[j], tr(p), tr(blank));
                    auto a = db.pattern(i).address(u, p);
                    auto c = db.pattern(j).address(v, tr(p));
#if defined(_MSC_VER)
                    _mm_prefetch(reinterpret_cast<const char*>(a), _MM_HINT_T2);
                    _mm_prefetch(reinterpret_cast<const char*>(c), _MM_HINT_T2);
#else
                    __builtin_prefetch(a, 0, 1);
                    __builtin_prefetch(c, 0, 1);
#endif
                    auto& q = next[generated++];
                    q.origin = &x;
                    q.a = a;
                    q.c = c;
                    q.u = u;
                    q.v = v;
                    q.p = p;
                    q.d = d;
                    q.i = i;
                    q.j = j;
                }
            }
            for (int k = 0; k < generated; k++) {
                auto& q = next[k];
                const auto& x = *q.origin;
                int i = q.i, j = q.j;
                int a = *q.a, c = *q.c;
                if (a + x.cost[i ^ 1] >= x.left || c + x.cost[j ^ 1] >= x.left)
                    continue;
                auto& y = pending.emplace_back(x);
                y.pos[i] = q.u;
                y.pos[j] = q.v;
                y.cost[i] = Byte(a);
                y.cost[j] = Byte(c);
                y.prev = x.b;
                y.b = q.p;
                y.left = x.left - 1;
                auto t = (x.tiles >> (q.p * 4)) & 15;
                y.tiles ^= (t << (x.b * 4)) | (t << (q.p * 4));
                int depth = left - x.left;
                y.moves[depth / 32] |= uint64_t(q.d) << (2 * (depth % 32));
            }
        }
        return false;
    }
};
} // namespace fourth

#include <condition_variable>
#include <mutex>

namespace fourth {

// Workers are reused across IDA* iterations and requests. A single solver
// owns one immutable database. Parallel work has a separate local stack.
template <class Search> class Split4 {
    const Region4& db;
    const Grid& g;
    std::mutex request, dispatch;
    std::condition_variable_any ready;
    std::condition_variable done;
    std::vector<Prefix4> tasks;
    std::atomic<unsigned> next{0};
    std::atomic<bool> found{false};
    std::atomic<uint64_t> total{0};
    unsigned generation = 0;
    size_t waiting = 0;
    int left = 0;
    std::string tail;
    std::vector<std::jthread> pool;

    void work(Search& local) {
        local.nodes = 0;
        local.path.clear();
        while (!found.load(std::memory_order_relaxed)) {
            auto i = next.fetch_add(1, std::memory_order_relaxed);
            if (i >= tasks.size())
                break;
            const auto& p = tasks[i];
            if (local.init(p.board) > left || !local.dfs(p.board.b, p.prev, left))
                continue;
            if (!found.exchange(true)) {
                tail = local.path;
                for (int j = 0; j < Prefix4::length; j++)
                    tail += dirs[p.moves >> (2 * j) & 3];
            }
            break;
        }
        total.fetch_add(local.nodes, std::memory_order_relaxed);
    }

  public:
    Split4(const Region4& data, const Grid& grid, unsigned threads) : db(data), g(grid) {
        for (unsigned i = 1; i < threads; i++)
            pool.emplace_back([this](std::stop_token stop) {
                Search local(db, g);
                unsigned seen = 0;
                std::unique_lock lock(dispatch);
                while (ready.wait(lock, stop, [&]() { return generation != seen; })) {
                    seen = generation;
                    lock.unlock();
                    work(local);
                    lock.lock();
                    if (--waiting == 0)
                        done.notify_one();
                }
            });
    }

    std::pair<std::string, uint64_t> solve(const Board& s, uint64_t threshold) {
        std::lock_guard ensure(request);
        tasks.clear();
        Search base(db, g);
        uint64_t nodes = 0;
        for (int bound = base.init(s);; bound += 2) {
            if (nodes < threshold || bound < Prefix4::length) {
                base.nodes = 0;
                bool ok = base.dfs(s.b, -1, bound);
                nodes += base.nodes;
                if (!ok)
                    continue;
                tail = base.path;
            } else {
                if (tasks.empty())
                    prefixes4(g, tasks, s);
                {
                    std::lock_guard lock(dispatch);
                    left = bound - Prefix4::length;
                    found = false;
                    next = 0;
                    total = 0;
                    waiting = pool.size();
                    generation++;
                }
                ready.notify_all();
                work(base);
                std::unique_lock lock(dispatch);
                done.wait(lock, [&]() { return !waiting; });
                nodes += total;
                if (!found)
                    continue;
            }
            std::reverse(tail.begin(), tail.end());
            return {tail, nodes};
        }
    }
};
} // namespace fourth
