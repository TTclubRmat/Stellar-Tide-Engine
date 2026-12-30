// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "board.h"
#include <fstream>
#include <bit>
#include <cstring>
#include <filesystem>

namespace slide {
// Alternative for high-volume services. Each pattern is identified by
// occupied squares, then a permutation of labels in ascending square order.
class Pattern {
    using Perm = std::array<Byte, 8>;
    using Rotation = std::array<uint16_t, 64>;
    using Mask = uint64_t;
    int k, n, split, factorial = 1;
    Mask full;
    std::vector<unsigned> low, high;
    unsigned row_id(Mask mask) const { return low[mask & ((Mask(1) << split) - 1)] + high[mask >> split]; }
    template <class F> void each_mask(F fn) const {
        for (Mask mask = (Mask(1) << k) - 1; mask <= full;) {
            fn(mask);
            Mask bit = mask & -mask, r = mask + bit;
            mask = r | (((r ^ mask) >> 2) / bit);
        }
    }
    std::vector<Rotation> rotation;
    std::vector<Byte> db;
    // On 5x5 and 6x6 keep the blank's component in the lookup. It can
    // change only when a tile belonging to the pattern moves.
    std::vector<std::array<unsigned, 36>> region;
    size_t table_size;

    int rank(const Perm& p) const {
        int result = 0;
        unsigned used = 0;
        for (int i = 0; i < k; i++) {
            result = result * (k - i) + p[i] - std::popcount(used & ((1u << p[i]) - 1));
            used |= 1u << p[i];
        }
        return result;
    }
    Mask reach(Mask wall, Mask start) const {
        Mask prev, left = full / ((Mask(1) << n) - 1), right = left << (n - 1);
        do {
            prev = start;
            start |= ((start << n) | (start >> n) | ((start & ~right) << 1) | ((start & ~left) >> 1)) &
                     ~wall & full;
        } while (start != prev);
        return start;
    }

  public:
    struct Position {
        Mask mask;
        unsigned perm;
    };
    explicit Pattern(int size, int width = 4) : k(size), n(width) {
        if (!((n == 4 && (k == 7 || k == 8)) || (n == 5 && k == 6) || (n == 6 && k == 5)))
            throw std::invalid_argument("pattern size");
        for (int i = 2; i <= k; i++)
            factorial *= i;
        full = (Mask(1) << (n * n)) - 1;
        split = (n * n) / 2;
        low.resize(1u << split);
        high.resize(1u << (n * n - split));
        // Rank a fixed-popcount mask by the number of preceding upper
        // blocks, plus its rank among low halves with the same popcount.
        unsigned counts[20]{};
        for (unsigned i = 0; i < low.size(); i++)
            low[i] = counts[std::popcount(i)]++;
        unsigned length = 0;
        for (unsigned i = 0; i < high.size(); i++) {
            high[i] = length;
            int bits = k - std::popcount(i);
            if (bits >= 0)
                length += counts[bits];
        }
        table_size = size_t(length) * factorial;
        if (n >= 5) {
            region.resize(length);
            unsigned id = 0;
            each_mask([&](Mask mask) {
                auto& row = region[row_id(mask)];
                for (Mask todo = mask ^ full; todo;) {
                    Mask open = reach(mask, todo & -todo);
                    for (auto v = open; v; v &= v - 1)
                        row[std::countr_zero(v)] = id;
                    id++;
                    todo ^= open;
                }
            });
            table_size = size_t(id) * factorial;
        }
        db.resize(table_size, 255);
        rotation.resize(factorial);
        for (int id = 0; id < factorial; id++) {
            Perm p{};
            int code = id;
            unsigned used = 0;
            int divisor = factorial;
            for (int i = 0; i < k; i++) {
                divisor /= k - i;
                unsigned free = ~used;
                for (int j = code / divisor; j > 0; j--)
                    free &= free - 1;
                code %= divisor;
                p[i] = Byte(std::countr_zero(free));
                used |= 1u << p[i];
            }
            for (int a = 0; a < k; a++)
                for (int b = std::max(0, a - n + 1); b < std::min(k, a + n); b++) {
                    Perm q = p;
                    for (int i = a; i < b; i++)
                        std::swap(q.at(i), q.at(i + 1));
                    for (int i = a; i > b; i--)
                        std::swap(q.at(i), q.at(i - 1));
                    rotation[id][a * 8 + b] = uint16_t(rank(q));
                }
        }
    }
    Position encode(const Perm& slots) const {
        Perm order{};
        Mask mask = 0;
        for (int i = 0; i < k; i++)
            mask |= Mask(1) << slots[i];
        for (int i = 0; i < k; i++)
            order[std::popcount(mask & ((Mask(1) << slots[i]) - 1))] = Byte(i);
        return {mask, unsigned(rank(order))};
    }
    Position encode(const Board& s, bool transpose) const {
        Perm order{};
        int count = 0;
        unsigned mask = 0;
        for (int p = 0; p < 16; p++) {
            auto tr = [](int a) { return a / 4 + a % 4 * 4; };
            int t = s.a[transpose ? tr(p) : p];
            if (!t)
                continue;
            int tile = transpose ? tr(t - 1) : t - 1;
            if ((tile < 8) != (k == 8))
                continue;
            mask |= 1u << p;
            order[count++] = Byte(tile % 8);
        }
        return {mask, unsigned(rank(order))};
    }
    static unsigned shift(Mask mask, int from, int to) {
        int a = std::popcount(mask & ((Mask(1) << from) - 1));
        int b = std::popcount(mask & ((Mask(1) << to) - 1)) - (from < to);
        return unsigned(a * 8 + b);
    }
    Position move(Position x, int from, int to) const {
        if (std::abs(from - to) > 1)
            x.perm = rotation[x.perm][shift(x.mask, from, to)];
        x.mask ^= (Mask(1) << from) | (Mask(1) << to);
        return x;
    }
    int value(Position x) const { return db[row_id(x.mask) * factorial + x.perm]; }
    int value(Position x, int blank, int table) const {
        auto row = region[row_id(x.mask)][blank];
        return db[table * table_size + size_t(row) * factorial + x.perm];
    }
    bool same_region(Mask goal, int blank) const {
        return (reach(goal, Mask(1) << (n * n - 1)) & (Mask(1) << blank)) != 0;
    }
    void build(Mask goal = 0) {
        struct Edge {
            unsigned target, rotation;
        };
        struct Component {
            Mask mask, open;
            std::vector<Edge> edges;
            std::vector<uint16_t> current, next;
        };
        Grid g(n);
        std::vector<Component> parts;
        std::vector<std::array<unsigned, 36>> compact;
        if (n == 4)
            compact.resize(db.size() / factorial);
        auto& index = n == 4 ? compact : region;
        each_mask([&](Mask mask) {
            Mask todo = mask ^ full;
            while (todo) {
                Mask open = reach(mask, todo & -todo);
                if (n == 4) {
                    for (auto v = open; v; v &= v - 1)
                        index[row_id(mask)][std::countr_zero(v)] = unsigned(parts.size());
                }
                parts.push_back({mask, open, {}, {}, {}});
                todo ^= open;
            }
        });
        for (auto& c : parts) {
            for (auto v = c.open; v; v &= v - 1) {
                int b = std::countr_zero(v);
                for (int p : g.next[b])
                    if (p >= 0 && (c.mask & (Mask(1) << p))) {
                        Mask next = c.mask ^ (Mask(1) << b) ^ (Mask(1) << p);
                        c.edges.push_back({index[row_id(next)][p], shift(c.mask, p, b)});
                    }
            }
        }
        // Keep different connected regions of the blank separate in BFS.
        // Only the 4x4 lookup takes the minimum over all such regions.
        std::vector<Byte> seen(parts.size() * factorial);
        if (!goal)
            goal = k == 8 ? 0x00ff : 0x7f00;
        unsigned root = index[row_id(goal)][g.m - 1];
        parts[root].current.push_back(0);
        seen[root * factorial] = 1;
        for (int depth = 0;; depth++) {
            size_t pending = 0;
            for (auto& c : parts) {
                if (c.current.empty())
                    continue;
                size_t id = n == 4 ? row_id(c.mask) : size_t(&c - parts.data());
                auto row = db.data() + id * factorial;
                for (auto p : c.current)
                    if (row[p] == 255)
                        row[p] = Byte(depth);
                for (auto e : c.edges) {
                    auto visited = seen.data() + size_t(e.target) * factorial;
                    auto& dest = parts[e.target].next;
                    for (auto p : c.current) {
                        auto t = rotation[p][e.rotation];
                        if (visited[t])
                            continue;
                        visited[t] = 1;
                        dest.push_back(t);
                    }
                }
                c.current.clear();
            }
            for (auto& c : parts) {
                pending += c.next.size();
                c.next.swap(c.current);
            }
            if (!pending)
                break;
            if (depth % 8 == 0)
                std::cerr << k << " " << depth << " " << pending << std::endl;
        }
        if (std::find(db.begin(), db.end(), 255) != db.end())
            throw std::logic_error("incomplete PDB");
    }
    void save(std::ostream& out) const { out.write(reinterpret_cast<const char*>(db.data()), db.size()); }
    void read(std::istream& in, uint64_t& hash, size_t tables = 1) {
        db.resize(table_size * tables);
        in.read(reinterpret_cast<char*>(db.data()), db.size());
        if (!in)
            throw std::runtime_error("short PDB");
        for (size_t i = 0; i < db.size(); i += 8) {
            uint64_t word;
            std::memcpy(&word, db.data() + i, 8);
            if constexpr (std::endian::native == std::endian::big) {
                word = 0;
                for (int j = 7; j >= 0; j--)
                    word = (word << 8) | db[i + j];
            }
            hash = hash * 131 + word;
        }
    }
};
} // namespace slide
