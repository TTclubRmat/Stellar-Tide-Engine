// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "pattern.h"

namespace slide {
// The canonical 5x5 corner rectangle occurs three times. For 6x6
// seven compact groups of five tiles come from five patterns.
class Cover {
    Pattern db;
    int groups;
    int owner[2][36]{};
    int label[2][36]{};
    int square[2][7][36]{};
    int which[7]{};

  public:
    static std::vector<uint64_t> masks(int n) {
        if (n == 5)
            return {0xe7, (1u << 12) | (7u << 17) | (3u << 22)};
        if (n == 6)
            return {391, 199, 782, 3195136, 902};
        throw std::invalid_argument("no cover");
    }
    explicit Cover(int n, const std::filesystem::path& file) : db(11 - n, n), groups(n == 5 ? 4 : 7) {
        auto goals = masks(n);
        std::ifstream in(file, std::ios::binary);
        uint64_t hash = 0;
        db.read(in, hash, goals.size());
        uint64_t expected = n == 5 ? 16611872797838395296ULL : 8447314108327619482ULL;
        if (hash != expected || in.peek() != EOF)
            throw std::runtime_error("PDB checksum mismatch");
        for (int j = 0; j < 2; j++) {
            bool taken[36]{};
            for (int k = 0; k < groups; k++) {
                constexpr int maps6[] = {0, 1, 2, 3, 2, 1, 4};
                constexpr int ops6[] = {0, 4, 1, 4, 7, 2, 6};
                int id = n == 5 ? (k == 3) : maps6[k];
                which[k] = id;
                for (int p = 0; p < n * n; p++) {
                    int a = j ? p % n : p / n, b = j ? p / n : p % n;
                    int q = a * n + b;
                    if (n == 5 && k == 1)
                        q = (n - 1 - b) * n + a;
                    if (n == 5 && k == 2)
                        q = b * n + (n - 1 - a);
                    if (n == 6) {
                        if (ops6[k] & 1)
                            std::swap(a, b);
                        q = (ops6[k] & 2 ? 5 - a : a) * 6 + (ops6[k] & 4 ? 5 - b : b);
                    }
                    square[j][k][p] = q;
                    if (!(goals[id] & (1ULL << q)))
                        continue;
                    if (p == n * n - 1 || taken[p])
                        throw std::logic_error("invalid partition");
                    taken[p] = true;
                    owner[j][p + 1] = k;
                    label[j][p + 1] = std::popcount(goals[id] & ((1ULL << q) - 1));
                }
                if (!db.same_region(goals[id], square[j][k][n * n - 1]))
                    throw std::logic_error("wrong goal component");
            }
        }
    }

    struct State {
        Pattern::Position pos[2][7];
        int cost[2][7], sum[2];
    };
    struct Change {
        Pattern::Position pos[2];
        int cost[2];
    };
    int init(State& state, const Board& s, int m) const {
        for (int j = 0; j < 2; j++) {
            std::array<Byte, 8> slots[7]{};
            for (int i = 0; i < m; i++)
                if (int t = s.a[i]) {
                    int k = owner[j][t];
                    slots[k][label[j][t]] = Byte(square[j][k][i]);
                }
            state.sum[j] = 0;
            for (int k = 0; k < groups; k++) {
                state.pos[j][k] = db.encode(slots[k]);
                state.sum[j] += state.cost[j][k] = db.value(state.pos[j][k], square[j][k][s.b], which[k]);
            }
        }
        return std::max(state.sum[0], state.sum[1]);
    }
    bool allowed(const State& s, Change& next, int t, int p, int b, int bound) const {
        for (int j = 0; j < 2; j++) {
            int k = owner[j][t];
            next.pos[j] = db.move(s.pos[j][k], square[j][k][p], square[j][k][b]);
            next.cost[j] = db.value(next.pos[j], square[j][k][p], which[k]);
            if (s.sum[j] + next.cost[j] - s.cost[j][k] >= bound)
                return false;
        }
        return true;
    }
    void swap(State& s, Change& x, int t) const {
        for (int j = 0; j < 2; j++) {
            int k = owner[j][t];
            s.sum[j] += x.cost[j] - s.cost[j][k];
            std::swap(s.pos[j][k], x.pos[j]);
            std::swap(s.cost[j][k], x.cost[j]);
        }
    }
};
} // namespace slide
