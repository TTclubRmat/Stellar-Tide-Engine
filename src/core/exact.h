// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "parallel4.h"
#include "region.h"

namespace fourth {
using namespace slide;

class Exact3 {
    using State = std::array<Byte, 9>;
    std::vector<Byte> direction;
    static int rank(const State& a) {
        unsigned mask = 0;
        int h = 0;
        for (int i = 0; i < 8; i++) {
            unsigned bit = 1u << a[i];
            h = h * (9 - i) + a[i] - std::popcount(mask & (bit - 1));
            mask |= bit;
        }
        return h;
    }

  public:
    Exact3(const Grid& g) : direction(362880, 255) {
        std::vector<State> q;
        q.reserve(181440);
        q.push_back({1, 2, 3, 4, 5, 6, 7, 8, 0});
        direction[rank(q[0])] = 4;
        for (size_t i = 0; i < q.size(); i++) {
            if (!(i & 2047))
                checkpoint();
            State v = q[i];
            int b = int(std::find(v.begin(), v.end(), 0) - v.begin());
            for (int d = 0; d < 4; d++) {
                int p = g.next[b][d];
                if (p < 0)
                    continue;
                std::swap(v[b], v[p]);
                auto& move = direction[rank(v)];
                if (move == 255) {
                    move = Byte(d ^ 1);
                    q.push_back(v);
                }
                std::swap(v[b], v[p]);
            }
        }
        if (q.size() != 181440)
            throw std::logic_error("incomplete 3x3 table");
    }
    std::string solve(const Grid& g, const Board& s) const {
        State v;
        std::copy_n(s.a.begin(), 9, v.begin());
        int b = s.b;
        std::string path;
        for (int d = direction[rank(v)]; d != 4; d = direction[rank(v)]) {
            if (d > 3 || path.size() >= 31)
                throw std::logic_error("invalid lookup");
            int p = g.next[b][d];
            std::swap(v[b], v[p]);
            b = p;
            path += dirs[d];
        }
        return path;
    }
};

struct Region4 {
    RegionPattern seven{7}, eight{8};
    explicit Region4(const std::string& file) {
        uint64_t hash = 0;
        std::ifstream in(file, std::ios::binary);
        seven.read(in, hash);
        eight.read(in, hash);
        if (hash != 2661799824320727460ULL || in.peek() != EOF)
            throw std::runtime_error("region78.db checksum");
    }
    const RegionPattern& pattern(int i) const { return i % 2 ? seven : eight; }
};

} // namespace fourth
