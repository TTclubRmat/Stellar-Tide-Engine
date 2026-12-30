// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "packed.h"
#include <memory>
namespace slide {
// Sparse sum with clipped-square activation. The policy depends on the
// current location of the blank. An optional local view is used for 6x6.
class IntSum {
    static constexpr int C = 256;
    struct alignas(64) Acc {
        int16_t v[C];
        __m256i get(int k) const { return _mm256_load_si256((const __m256i*)(v + k)); }
        void put(int k, __m256i a) { _mm256_store_si256((__m256i*)(v + k), a); }
    };
    struct Head {
        Acc w;
        float scale;
    };
    const Grid& g;
    const int cols;
    std::vector<Acc> table, hidden;
    std::vector<Head> policy;
    Acc bias;
    Head weight;
    float offset;
    int shift = 4;
    Rows slots;
    std::vector<float> current, values;
    std::unique_ptr<PackedView<32, false>> cnn;

    __m256i activate(__m256i x) const {
        x = _mm256_max_epi16(_mm256_setzero_si256(), x);
        auto cap = _mm256_set1_epi16(int16_t(16384 >> shift));
        x = _mm256_sll_epi16(_mm256_min_epi16(x, cap), _mm_cvtsi32_si128(shift));
        return _mm256_mulhrs_epi16(x, x);
    }
    static float total(__m256i sum, const Head& h) {
        auto x = _mm256_cvtepi32_ps(sum);
        auto a = _mm_add_ps(_mm256_castps256_ps128(x), _mm256_extractf128_ps(x, 1));
        a = _mm_add_ps(a, _mm_movehl_ps(a, a));
        return h.scale * _mm_cvtss_f32(_mm_add_ss(a, _mm_shuffle_ps(a, a, 1)));
    }
    void logits(int row, int b, float* logp) const {
        __m256i acc[4]{};
        for (int k = 0; k < C; k += 16) {
            auto y = activate(hidden[row].get(k));
            for (int d = 0; d < 4; d++)
                acc[d] = _mm256_add_epi32(acc[d], _mm256_madd_epi16(y, policy[b * 4 + d].w.get(k)));
        }
        float top = -1e20f;
        for (int d = 0; d < 4; d++) {
            logp[d] = total(acc[d], policy[b * 4 + d]) + (cnn ? cnn->policy(row, b, d) : 0.f);
            top = std::max(top, logp[d]);
        }
        float den = 0;
        for (int d = 0; d < 4; d++)
            den += std::exp(logp[d] - top);
        top += std::log(den);
        for (int d = 0; d < 4; d++)
            logp[d] -= top;
    }
    template <bool Save> float move(int src, int dst, int b, int p, int t) {
        auto sum = _mm256_setzero_si256();
        for (int k = 0; k < C; k += 16) {
            auto delta = _mm256_sub_epi16(table[b * cols + t].get(k), table[p * cols + t].get(k));
            auto x = _mm256_add_epi16(hidden[src].get(k), delta);
            if constexpr (Save)
                hidden[dst].put(k, x);
            else
                sum = _mm256_add_epi32(sum, _mm256_madd_epi16(activate(x), weight.w.get(k)));
        }
        return total(sum, weight) + offset;
    }

  public:
    IntSum(const Grid& grid, const std::string& file, bool reverse = false)
        : g(grid), cols(g.m + int(reverse)), table(g.m * cols), policy(4 * g.m) {
        using Float = std::array<float, C>;
        std::ifstream f(file, std::ios::binary);
        std::vector<Float> a(table.size());
        Float start{};
        auto load = [&](auto& x) { f.read(reinterpret_cast<char*>(&x), sizeof x); };
        for (auto& t : a)
            load(t);
        load(start);
        auto head = [&](Head& h) {
            Float x{};
            load(x);
            float norm = 1e-7f;
            for (float z : x)
                norm = std::max(norm, std::abs(z));
            for (int j = 0; j < C; j++)
                h.w.v[j] = int16_t(std::round(x[j] / norm * 4096.f));
            h.scale = norm / (8192.f * 4096.f);
        };
        head(weight);
        load(offset);
        for (auto& h : policy)
            head(h);
        if (!f)
            throw std::runtime_error("truncated weights");
        if (f.peek() != EOF)
            cnn = std::make_unique<PackedView<32, false>>(g, file + ".cnn");
        float bound = 0;
        for (int j = 0; j < C; j++) {
            float v = std::abs(start[j]);
            for (int p = 0; p < g.m; p++) {
                float limit = 0;
                for (int t = 0; t < cols; t++)
                    limit = std::max(limit, std::abs(a[p * cols + t][j]));
                v += limit;
            }
            bound = std::max(bound, v);
        }
        while (bound * (16384 >> shift) > 32000.f && shift < 13)
            shift++;
        if (shift >= 13)
            throw std::runtime_error("unsafe quantization scale");
        const float scale = float(16384 >> shift);
        for (int j = 0; j < C; j++)
            bias.v[j] = int16_t(std::round(start[j] * scale));
        for (int p = 0; p < g.m; p++)
            for (int j = 0; j < C; j++) {
                int z = int(std::round(a[p * cols][j] * scale));
                bias.v[j] = int16_t(bias.v[j] + z);
                for (int t = 1; t < cols; t++)
                    table[p * cols + t].v[j] = int16_t(int(std::round(a[p * cols + t][j] * scale)) - z);
            }
    }
    float init(const Board& s, int width, float* logp) {
        slots.init(width);
        hidden.resize(width);
        current.resize(width);
        values.resize(4 * width);
        hidden[0] = bias;
        for (int p = 0; p < g.m; p++)
            if (int t = s.a[p])
                for (int k = 0; k < C; k += 16)
                    hidden[0].put(k, _mm256_add_epi16(hidden[0].get(k), table[p * cols + t].get(k)));
        float other = cnn ? cnn->init(s, width) : 0;
        current[0] = move<false>(0, 0, 0, 0, 0);
        logits(0, s.b, logp);
        return current[0] + other;
    }
    float delta(int row, int b, int d, int t) {
        int src = slots[row];
        float v = move<false>(src, 0, b, g.next[b][d], t);
        values[row * 4 + d] = v;
        return v - current[src] + (cnn ? cnn->delta(src, b, d, t) : 0.f);
    }
    template <class Options> void plan(int count, const Options& options) { slots.plan(count, options); }
    void keep(int row, int id, int b, int t, int p, float* logp) {
        int src = slots[id / 4], dst = slots.allocate(row, id);
        if (cnn)
            cnn->keep(dst, src, b, id % 4, t);
        move<true>(src, dst, b, p, t);
        current[dst] = values[id];
        logits(dst, p, logp);
    }
    void advance() { slots.advance(); }
};

struct ReverseSum : IntSum {
    ReverseSum(const Grid& g, const std::string& path) : IntSum(g, path, true) {}
};
} // namespace slide
