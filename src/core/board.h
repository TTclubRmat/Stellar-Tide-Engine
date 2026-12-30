// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <atomic>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace slide {
using Byte = uint8_t;
using Clock = std::chrono::steady_clock;
// One live solve per engine process. The deadline is immutable while workers run.
struct Interrupted {};
inline std::atomic<bool> stopping = false;
inline auto deadline = Clock::time_point::max();
inline void checkpoint() {
    if (stopping.load(std::memory_order_relaxed) ||
        (deadline != Clock::time_point::max() && Clock::now() >= deadline))
        throw Interrupted{};
}
inline constexpr char dirs[] = "UDLR";

struct Board {
    std::array<Byte, 100> a{};
    int b = 0;
};

struct Grid {
    int n, m;
    int next[100][4]{};
    int dist[100][101]{};
    uint64_t key[100][101]{};
    unsigned cuts[100]{};

    explicit Grid(int size) : n(size), m(0) {
        if (n < 3 || n > 10)
            throw std::invalid_argument("size");
        m = n * n;
        std::mt19937_64 rng(3119);
        for (int p = 0; p < m; p++) {
            cuts[p] = ((1u << (p / n)) - 1) | (((1u << (p % n)) - 1) << 10);
            next[p][0] = p >= n ? p - n : -1;
            next[p][1] = p + n < m ? p + n : -1;
            next[p][2] = p % n ? p - 1 : -1;
            next[p][3] = p % n < n - 1 ? p + 1 : -1;
            dist[p][m] = n - 1 - p / n + n - 1 - p % n;
            for (int t = 0; t < m; t++) {
                int q = t ? t - 1 : m - 1;
                dist[p][t] = std::abs(p / n - q / n) + std::abs(p % n - q % n);
                key[p][t] = rng();
            }
        }
        // An arbitrary target blank can leave the last square numbered.
        for (int p = 0; p < m; p++)
            key[p][m] = rng();
    }
    Board parse(const std::vector<int>& v) const {
        if (int(v.size()) != m)
            throw std::invalid_argument("size");
        Board s;
        bool seen[100]{};
        for (int i = 0; i < m; i++) {
            if (v[i] < 0 || v[i] >= m || seen[v[i]])
                throw std::invalid_argument("permutation");
            seen[v[i]] = true;
            s.a[i] = Byte(v[i]);
            if (!v[i])
                s.b = i;
        }
        return s;
    }
    bool solvable(const Board& s) const {
        int inv = (n % 2 ? 0 : n - 1 - s.b / n);
        for (int i = 0; i < m; i++)
            for (int j = 0; j < i; j++)
                inv += s.a[i] && s.a[j] > s.a[i];
        return !(inv & 1);
    }
    void step(Board& s, int d) const {
        int p = next[s.b][d];
        if (p < 0)
            throw std::logic_error("illegal move");
        std::swap(s.a[p], s.a[s.b]);
        s.b = p;
    }
    void replay(Board& s, const std::string& path) const {
        for (char c : path) {
            int d = int(std::find(dirs, dirs + 4, c) - dirs);
            if (d == 4)
                throw std::logic_error("direction");
            step(s, d);
        }
    }
    int md(const Board& s) const {
        int h = 0;
        for (int i = 0; i < m; i++)
            if (s.a[i])
                h += dist[i][s.a[i]];
        return h;
    }
    // Every tile excluded from an increasing subsequence has to leave and
    // return to the line. Row and column charges use orthogonal moves.
    int conflict(const Board& s, int line) const {
        bool col = line >= n;
        int at = col ? line - n : line * n;
        unsigned tails = 0;
        int count = 0;
        for (int i = 0; i < n; i++, at += col ? n : 1) {
            int x = s.a[at] - 1;
            if (x < 0 || (col ? x % n + n : x / n) != line)
                continue;
            unsigned bit = 1u << (col ? x / n : x % n);
            unsigned above = tails & (0u - bit);
            tails = (tails ^ (above & (0u - above))) | bit;
            count++;
        }
        return count - std::popcount(tails);
    }
    // Each bit names a boundary between adjacent rows or columns.
    // If no numbered tile has to cross it in MD, the hole starts and
    // ends on the same side. To visit a misplaced tile on the other
    // side, it has to cross at least twice.
    unsigned empty_cuts(const Board& s, int goal_blank) const {
        unsigned required = 0, paid = 0;
        for (int i = 0; i < m; i++) {
            int u = s.a[i] - 1;
            if (u < 0 || u == i)
                continue;
            required |= cuts[i] ^ cuts[goal_blank];
            paid |= cuts[i] ^ cuts[u];
        }
        return required & ~paid;
    }
    int approach(const Board& s, const int* conflicts) const {
        unsigned missing = empty_cuts(s, m - 1);
        if (!missing)
            return 0;
        // A tile forced to leave its own line may cover one adjacent
        // round trip. Match as many as possible, consuming the leftmost
        // available boundary first. Only unmatched trips are extra.
        for (int i = 0; i < 2 * n; i++)
            if (int capacity = conflicts[i]) {
                unsigned bit = 1u << (i < n ? i : i - n + 10);
                if (missing & (bit >> 1)) {
                    missing &= ~(bit >> 1);
                    capacity--;
                }
                if (capacity)
                    missing &= ~bit;
            }
        return 2 * std::popcount(missing);
    }
    int lower(const Board& s) const {
        int h = md(s);
        for (int i = 0; i < 2 * n; i++)
            h += 2 * conflict(s, i);
        return h;
    }
};
} // namespace slide
