// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "parallel4.h"
#include "board.h"
#include <filesystem>
#include <fstream>

namespace slide {
// The six-cell rectangle can be reused by vertical reflection. The
// complement of each target pattern is connected, including the blank.
struct Tables4 {
    std::vector<Byte> rect, strip;
    static unsigned flood(unsigned wall, unsigned open) {
        unsigned prev;
        do {
            prev = open;
            open |= ((open << 4) | (open >> 4) | ((open & 0x7777) << 1) | ((open & 0xeeee) >> 1)) & ~wall &
                    65535;
        } while (prev != open);
        return open;
    }
    static std::vector<Byte> build(unsigned root, int k) {
        std::vector<Byte> db(size_t(1) << (4 * k), 255);
        std::vector<uint16_t> visited(db.size());
        std::vector<unsigned> cur, next;
        // Pending entries store the new blank in the most significant nibble.
        cur.push_back(root | (15u << 28));
        for (int depth = 0; !cur.empty(); depth++) {
            next.clear();
            for (unsigned item : cur) {
                unsigned key = item & 0xffffff;
                unsigned blank = 1u << (item >> 28);
                if (blank & visited[key])
                    continue;
                unsigned wall = 0;
                for (int i = 0; i < 4 * k; i += 4)
                    wall |= 1u << ((key >> i) & 15);
                unsigned open = flood(wall, blank);
                visited[key] |= uint16_t(open);
                if (db[key] == 255)
                    db[key] = Byte(depth);
                for (int i = 0; i < 4 * k; i += 4) {
                    unsigned p = (key >> i) & 15;
                    unsigned bit = 1u << p;
                    unsigned nb = (bit >> 4) | (bit << 4) | ((bit & 0x7777) << 1) | ((bit & 0xeeee) >> 1);
                    for (unsigned v = nb & open; v; v &= v - 1) {
                        unsigned q = std::countr_zero(v);
                        unsigned to = key ^ ((p ^ q) << i);
                        if (!(visited[to] & bit))
                            next.push_back(to | (p << 28));
                    }
                }
            }
            cur.swap(next);
        }
        return db;
    }
    explicit Tables4(const std::filesystem::path& file = {}) {
        if (file.empty()) {
            rect = build(0x654210, 6);
            strip = build(0xb73, 3);
        } else {
            rect.resize(1u << 24);
            strip.resize(1u << 12);
            std::ifstream in(file, std::ios::binary);
            for (auto db : {&rect, &strip})
                in.read(reinterpret_cast<char*>(db->data()), db->size());
            if (!in || in.peek() != EOF)
                throw std::runtime_error("invalid PDB size");
        }
        // Check accidental corruption before using these values as lower bounds.
        uint64_t hash = 0;
        for (auto db : {&rect, &strip})
            for (auto v : *db)
                hash = hash * 131 + v;
        if (hash != 13882925358432359350ULL)
            throw std::runtime_error("PDB checksum mismatch");
    }
    void save(const std::filesystem::path& file) const {
        std::ofstream out(file, std::ios::binary);
        for (auto db : {&rect, &strip})
            out.write(reinterpret_cast<const char*>(db->data()), db->size());
        out.close();
        if (!out)
            throw std::runtime_error("PDB write failed");
    }
};

struct Exact4 {
    const Tables4& db;
    const Grid& g;
    Byte group[2][16]{}, shift[2][16]{};
    unsigned code[2][3]{};
    int cost[2][3]{}, total[2]{};
    Board s;
    std::string path;
    uint64_t nodes = 0;
    static unsigned transpose(unsigned p) { return (p >> 2) | ((p & 3) << 2); }

    Exact4(const Tables4& tables, const Grid& grid) : db(tables), g(grid) {
        for (int t = 1; t < 16; t++)
            for (int j = 0; j < 2; j++) {
                unsigned p = j ? transpose(t - 1) : t - 1;
                int k = p % 4 == 3 ? 2 : int(p >= 8);
                group[j][t] = Byte(k);
                if (k == 1)
                    p ^= 12;
                shift[j][t] = Byte(4 * (k == 2 ? p / 4 : p / 4 * 3 + p % 4));
            }
    }
    int value(int k, unsigned index) const { return k == 2 ? db.strip[index] : db.rect[index]; }
    int init(const Board& start) {
        s = start;
        for (int j = 0; j < 2; j++) {
            total[j] = 0;
            std::fill_n(code[j], 3, 0u);
            for (unsigned p = 0; p < 16; p++)
                if (int t = s.a[p]) {
                    int k = group[j][t];
                    unsigned q = j ? transpose(p) : p;
                    code[j][k] |= (q ^ (k == 1 ? 12u : 0u)) << shift[j][t];
                }
            for (int k = 0; k < 3; k++)
                total[j] += cost[j][k] = value(k, code[j][k]);
        }
        return std::max(total[0], total[1]);
    }
    bool dfs(int b, int last, int left) {
        if (!total[0])
            return true;
        if (!(nodes++ & 2047))
            checkpoint();
        for (int d = 0; d < 4; d++) {
            int p = g.next[b][d];
            if (p < 0 || p == last)
                continue;
            int t = s.a[p];
            int i = group[0][t], j = group[1][t];
            unsigned a = code[0][i], c = code[1][j];
            unsigned u = a ^ (unsigned(p ^ b) << shift[0][t]);
            unsigned v = c ^ (transpose(p ^ b) << shift[1][t]);
            int oi = cost[0][i], oj = cost[1][j];
            int vi = value(i, u), vj = value(j, v);
            if (total[0] - oi + vi >= left || total[1] - oj + vj >= left)
                continue;
            cost[0][i] = vi;
            cost[1][j] = vj;
            total[0] += vi - oi;
            total[1] += vj - oj;
            code[0][i] = u;
            code[1][j] = v;
            s.a[b] = Byte(t);
            if (dfs(p, b, left - 1)) {
                path += dirs[d];
                return true;
            }
            s.a[p] = Byte(t);
            code[0][i] = a;
            code[1][j] = c;
            total[0] += oi - vi;
            total[1] += oj - vj;
            cost[0][i] = oi;
            cost[1][j] = oj;
        }
        return false;
    }
    std::string solve(const Board& start) { return solve4(*this, start); }
};
} // namespace slide
