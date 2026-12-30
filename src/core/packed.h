// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "board.h"
#include <fstream>
#include <memory>
#include <immintrin.h>

namespace slide {
// 3x3 convolution. The nine individual input contributions are rounded
// once, so applying and undoing a move cannot introduce numerical drift.
template <int C, bool Goal, bool Wide = false> class PackedView {
    struct alignas(32) Vec {
        int16_t x[C];
        __m256i get(int k) const { return _mm256_load_si256((const __m256i*)(x + k)); }
#if defined(__AVX512VNNI__) && defined(__AVX512BW__)
        __m512i wide(int k) const { return _mm512_loadu_si512(x + k); }
#endif
        void add(const Vec& a) {
#if defined(__AVX512VNNI__) && defined(__AVX512BW__)
            if constexpr (Wide && C >= 32) {
                for (int k = 0; k < C; k += 32)
                    _mm512_storeu_si512(x + k, _mm512_add_epi16(wide(k), a.wide(k)));
                return;
            }
#endif
            for (int k = 0; k < C; k += 16)
                _mm256_store_si256((__m256i*)(x + k), _mm256_add_epi16(get(k), a.get(k)));
        }
    };
    struct Patch {
        int len = 0, cell[12]{};
        std::vector<Vec> delta;
    };
    const Grid& g;
    // Share precomputed read-only contributions between attempts. The
    // accumulator array belongs to one beam and is never shared.
    struct Weights {
        std::vector<Patch> patches;
        std::vector<std::array<Vec, 9>> conv;
    };
    std::shared_ptr<Weights> tables = std::make_shared<Weights>();
    std::vector<Vec> hidden;
    Vec zero;
    static_assert(C % 16 == 0 && C <= 64);
    Vec head[5];
    float off[5], unit[5];

    int kernel(int input, int output) const {
        int dr = input / g.n - output / g.n, dc = input % g.n - output % g.n;
        return std::max(std::abs(dr), std::abs(dc)) <= 1 ? (dr + 1) * 3 + dc + 1 : -1;
    }
    int key(int b, int d, int tile) const { return Goal ? tile - 1 : 4 * b + d; }

    static float sum(__m256i value) {
        __m256 x = _mm256_cvtepi32_ps(value);
        __m128 t = _mm_add_ps(_mm256_castps256_ps128(x), _mm256_extractf128_ps(x, 1));
        t = _mm_add_ps(t, _mm_movehl_ps(t, t));
        return _mm_cvtss_f32(_mm_add_ss(t, _mm_shuffle_ps(t, t, 1)));
    }
#if defined(__AVX512VNNI__) && defined(__AVX512BW__)
    // Fold the VNNI dot products to exactly the same eight sums as AVX2.
    static float sum(__m512i v) {
        return sum(_mm256_add_epi32(_mm512_castsi512_si256(v), _mm512_extracti64x4_epi64(v, 1)));
    }
#endif
    float read(const Vec& v, int h) const {
#if defined(__AVX512VNNI__) && defined(__AVX512BW__)
        if constexpr (Wide && C >= 32) {
            auto acc = _mm512_setzero_si512();
            for (int k = 0; k < C; k += 32) {
                auto z = _mm512_max_epi16(v.wide(k), _mm512_setzero_si512());
                acc = _mm512_dpwssd_epi32(acc, z, head[h].wide(k));
            }
            return off[h] + unit[h] * sum(acc);
        }
#endif
        auto acc = _mm256_setzero_si256();
        for (int k = 0; k < C; k += 16) {
            auto z = _mm256_max_epi16(v.get(k), _mm256_setzero_si256());
            acc = _mm256_add_epi32(acc, _mm256_madd_epi16(z, head[h].get(k)));
        }
        return off[h] + unit[h] * sum(acc);
    }

  public:
    PackedView(const Grid& grid, const std::string& file, const std::string& input = "") : g(grid) {
        auto& patches = tables->patches;
        patches.resize(Goal ? g.m : 4 * g.m);
        std::vector<float> lut;
        if (!input.empty()) {
            std::ifstream data(input, std::ios::binary);
            lut.resize(g.m * g.m * 32);
            data.read(reinterpret_cast<char*>(lut.data()), lut.size() * sizeof(float));
            if (!data || data.peek() != EOF)
                throw std::runtime_error("invalid embedding length");
        }
        std::ifstream f(file, std::ios::binary);
        float w[9][32][C], bias[C], out[5][C];
        auto load = [&](auto& x) { f.read(reinterpret_cast<char*>(&x), sizeof x); };
        load(w);
        load(bias);
        load(out);
        load(off);
        if (!f || f.peek() != EOF)
            throw std::runtime_error("invalid compact network");
        struct Projected {
            float v[9][C];
        };
        std::vector<Projected> features(g.m * g.m);
        float bound[9][C]{};
        int n = g.n;
        for (int p = 0; p < g.m; p++)
            for (int t = int(Goal); t < g.m; t++) {
                if (t == int(Goal))
                    slide::checkpoint();
                int end = t ? t - 1 : g.m - 1, r = p / n, c = p % n, a = end / n, b = end % n;
                float x[32]{};
                x[0] = p == end;
                x[1] = !t;
                x[2] = p == g.m - 1;
                x[3] = r == 0;
                x[4] = c == 0;
                x[5] = r == n - 1;
                x[6] = c == n - 1;
                x[7] = a == 0;
                x[8] = b == 0;
                x[9] = a == n - 1;
                x[10] = b == n - 1;
                x[11] = std::abs(a - r) / 5.f;
                x[12] = std::abs(b - c) / 5.f;
                x[13] = (2 * n - 2 - r - c) / (2.f * n);
                x[18 + std::clamp(a - r, -4, 4)] = 1;
                x[27 + std::clamp(b - c, -4, 4)] = 1;
                if (!lut.empty())
                    std::copy_n(lut.data() + (p * g.m + t) * 32, 32, x);
                for (int k = 0; k < 9; k++) {
                    auto& v = features[p * g.m + t].v[k];
                    for (int i = 0; i < 32; i++)
                        if (x[i])
                            for (int j = 0; j < C; j++)
                                v[j] += x[i] * w[k][i][j];
                    for (int j = 0; j < C; j++)
                        bound[k][j] = std::max(bound[k][j], std::abs(v[j]));
                }
            }
        float scale[C];
        for (int j = 0; j < C; j++) {
            float maximum = std::abs(bias[j]);
            for (int k = 0; k < 9; k++)
                maximum += bound[k][j];
            // At most ten rounding errors. A difference between two full
            // activations still fits in int16, even before rectification.
            scale[j] = 16000.f / std::max(1e-6f, maximum);
            zero.x[j] = int16_t(std::round(bias[j] * scale[j]));
        }
        for (int i = 0; i < 5; i++) {
            unit[i] = 1e-10f;
            for (int j = 0; j < C; j++)
                unit[i] = std::max(unit[i], std::abs(out[i][j] / scale[j]) / (C <= 32 ? 2048.f : 1024.f));
            for (int j = 0; j < C; j++)
                head[i].x[j] = int16_t(std::round(out[i][j] / scale[j] / unit[i]));
        }
        auto& conv = tables->conv;
        conv.resize(g.m * g.m);
        for (int p = 0; p < g.m * g.m; p++) {
            if (!(p & 127))
                slide::checkpoint();
            for (int k = 0; k < 9; k++)
                for (int j = 0; j < C; j++)
                    conv[p][k].x[j] = int16_t(std::round(features[p].v[k][j] * scale[j]));
        }
        for (int b = 0; b < g.m; b++)
            for (int d = 0; d < 4; d++) {
                int p = g.next[b][d];
                if (p < 0)
                    continue;
                for (int t = 1; t < g.m; t++) {
                    auto& patch = patches[key(b, d, t)];
                    if (!patch.len) {
                        for (int q = 0; q < g.m; q++) {
                            bool include =
                                Goal ? kernel(t - 1, q) >= 0 : (kernel(b, q) >= 0 || kernel(p, q) >= 0);
                            if (include)
                                patch.cell[patch.len++] = q;
                        }
                        patch.delta.resize((Goal ? 4 * g.m : g.m) * patch.len);
                    }
                    auto* dest = patch.delta.data() + (Goal ? 4 * b + d : t) * patch.len;
                    for (int i = 0; i < patch.len; i++) {
                        int q = patch.cell[i], a = kernel(Goal ? t - 1 : b, q),
                            c2 = kernel(Goal ? t - 1 : p, q);
                        for (int j = 0; j < C; j++) {
                            int v = 0;
                            if (a >= 0)
                                v += conv[b * g.m + t][a].x[j] - (Goal ? 0 : conv[b * g.m][a].x[j]);
                            if (c2 >= 0)
                                v += (Goal ? 0 : conv[p * g.m][c2].x[j]) - conv[p * g.m + t][c2].x[j];
                            dest[i].x[j] = int16_t(v);
                        }
                    }
                }
            }
    }
    float init(const Board& s, int width) {
        hidden.resize(width * g.m);
        std::fill_n(hidden.data(), g.m, zero);
        for (int p = 0; p < g.m; p++) {
            int t = s.a[p];
            if (Goal && !t)
                continue;
            for (int q = 0; q < g.m; q++) {
                int k = kernel(Goal ? t - 1 : p, q);
                if (k >= 0)
                    hidden[q].add(tables->conv[p * g.m + t][k]);
            }
        }
        float val = 0;
        for (int q = 0; q < g.m; q++)
            val += read(hidden[q], 0);
        return val;
    }
    float policy(int row, int q, int d) const { return read(hidden[row * g.m + q], d + 1); }
    float delta(int row, int b, int d, int t) const {
        const auto& patch = tables->patches[key(b, d, t)];
        auto* diff = patch.delta.data() + (Goal ? 4 * b + d : t) * patch.len;
        const auto* x = hidden.data() + row * g.m;
#if defined(__AVX512VNNI__) && defined(__AVX512BW__)
        if constexpr (Wide && C >= 32) {
            __m512i acc = _mm512_setzero_si512(), zero = _mm512_setzero_si512();
            for (int i = 0; i < patch.len; i++)
                for (int k = 0; k < C; k += 32) {
                    auto h = x[patch.cell[i]].wide(k), z = _mm512_add_epi16(h, diff[i].wide(k));
                    auto change = _mm512_sub_epi16(_mm512_max_epi16(z, zero), _mm512_max_epi16(h, zero));
                    acc = _mm512_dpwssd_epi32(acc, change, head[0].wide(k));
                }
            return unit[0] * sum(acc);
        }
#endif
        __m256i sum8 = _mm256_setzero_si256(), zero = _mm256_setzero_si256();
        for (int i = 0; i < patch.len; i++)
            for (int k = 0; k < C; k += 16) {
                auto h = x[patch.cell[i]].get(k), z = _mm256_add_epi16(h, diff[i].get(k));
                auto change = _mm256_sub_epi16(_mm256_max_epi16(z, zero), _mm256_max_epi16(h, zero));
                sum8 = _mm256_add_epi32(sum8, _mm256_madd_epi16(change, head[0].get(k)));
            }
        // Per lane, 2 * 16005 * 2048 * 24 < 2^31. Halve the weight scale at 64 channels.
        return unit[0] * sum(sum8);
    }
    void keep(int dst, int src, int b, int d, int t) {
        auto* out = hidden.data() + dst * g.m;
        if (src != dst)
            std::copy_n(hidden.data() + src * g.m, g.m, out);
        const auto& a = tables->patches[key(b, d, t)];
        auto* diff = a.delta.data() + (Goal ? 4 * b + d : t) * a.len;
        for (int j = 0; j < a.len; j++)
            out[a.cell[j]].add(diff[j]);
    }
};

class Rows {
    std::vector<int> slots, child, uses, free_;

  public:
    void init(int width) {
        slots.resize(width);
        child.resize(width);
        uses.resize(width);
        free_.reserve(width);
        slots[0] = 0;
    }
    int operator[](int row) const { return slots[row]; }
    template <class Options> void plan(int count, const Options& options) {
        std::fill(uses.begin(), uses.end(), 0);
        free_.clear();
        for (int i = 0; i < count; i++)
            uses[slots[options[i].id / 4]]++;
        for (int i = 0; i < int(slots.size()); i++)
            if (!uses[i])
                free_.push_back(i);
    }
    int allocate(int row, int id) {
        // Reuse the parent for its last child. Only branching requires a copy.
        int src = slots[id / 4], dst = src;
        if (--uses[src]) {
            dst = free_.back();
            free_.pop_back();
        }
        child[row] = dst;
        return dst;
    }
    void advance() { slots.swap(child); }
};

template <int A = 32, int B = 16, bool Embed = false, bool Wide = false> class LocalPair {
    const Grid& g;
    PackedView<A, false, Wide> current;
    PackedView<B, true, Wide> goal;
    Rows slots;
    void logits(int src, const Board& s, float* logp) const {
        float top = -1e20f;
        for (int d = 0; d < 4; d++) {
            int q = g.next[s.b][d];
            logp[d] = current.policy(src, s.b, d) + goal.policy(src, q < 0 ? g.m - 1 : s.a[q] - 1, d);
            top = std::max(top, logp[d]);
        }
        float sum = 0;
        for (int d = 0; d < 4; d++)
            sum += std::exp(logp[d] - top);
        top += std::log(sum);
        for (int d = 0; d < 4; d++)
            logp[d] -= top;
    }

  public:
    LocalPair(const Grid& g, const std::string& file)
        : g(g), current(g, file, Embed ? file + "." + std::to_string(g.n) + ".lut" : ""),
          goal(g, file + ".inv", Embed ? file + "." + std::to_string(g.n) + ".lut" : "") {}
    float init(const Board& s, int width, float* logp) {
        slots.init(width);
        float value = current.init(s, width) + goal.init(s, width);
        logits(0, s, logp);
        return value;
    }
    float delta(int row, int b, int d, int t) const {
        return current.delta(slots[row], b, d, t) + goal.delta(slots[row], b, d, t);
    }
    template <class Options> void plan(int count, const Options& options) { slots.plan(count, options); }
    void keep(int row, int id, int b, int t, int p, float* logp, const Board& board) {
        int src = slots[id / 4], dst = slots.allocate(row, id);
        current.keep(dst, src, b, id % 4, t);
        goal.keep(dst, src, b, id % 4, t);
        logits(dst, board, logp);
    }
    void advance() { slots.advance(); }
};
using PackedLocal = LocalPair<>;
} // namespace slide
