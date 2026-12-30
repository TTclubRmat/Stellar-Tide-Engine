// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "native_beam.h"
#include "intsum.h"
#include "inverted.h"
#include "construct.h"
#include <filesystem>
#include <future>

namespace fourth {
namespace fs = std::filesystem;
class CpuSearch {
    const bool single;
    Grid g;
    using Search = std::function<std::string(const Board&, int)>;
    std::vector<Search> attempts;
    template <class Model> void attach(std::shared_ptr<NativeBeam<Model>> beam, Params p) {
        attempts.emplace_back([this, beam, p](const Board& board, int limit) {
            auto run = [&](const Board& start) {
                if constexpr (std::is_same_v<Model, ReverseSum>)
                    return undo(beam->solve(inverted(g, start), p, limit));
                else
                    return beam->solve(start, p, limit);
            };
            if (!p.transpose)
                return run(board);
            auto tr = [&](int v) { return v % g.n * g.n + v / g.n; };
            Board x;
            x.b = tr(board.b);
            for (int i = 0; i < g.m; i++)
                if (board.a[i])
                    x.a[tr(i)] = Byte(tr(board.a[i] - 1) + 1);
            std::string path = run(x);
            for (char& d : path)
                d = d == 'U' ? 'L' : d == 'D' ? 'R' : d == 'L' ? 'U' : 'D';
            return path;
        });
    }

  protected:
    CpuSearch(int n, bool one) : single(one), g(n) {}
    template <class Model> void add(const fs::path& path, Params p) {
        if (!single || attempts.empty())
            attach(std::make_shared<NativeBeam<Model>>(g, path.string()), p);
    }
    template <class Model> void group(const fs::path& path, std::initializer_list<Params> list) {
        if (single) {
            add<Model>(path, *list.begin());
            return;
        }
        const NativeBeam<Model> beam(g, path.string());
        for (const auto& p : list)
            attach(std::make_shared<NativeBeam<Model>>(beam), p);
    }

  private:
    using Report = std::function<void(const std::string&)>;
    std::string search(const Board& board, int limit, const Report& report = {}) {
        auto run = [&](size_t i) {
            auto path = attempts[i](board, limit);
            if (report && !path.empty())
                report(path);
            return path;
        };
        std::vector<std::future<std::string>> tasks;
        for (size_t i = 1; i < attempts.size(); i++)
            tasks.emplace_back(std::async(std::launch::async, run, i));
        auto path = run(0);
        for (auto& worker : tasks) {
            auto p = worker.get();
            if (!p.empty() && (path.empty() || path.size() > p.size()))
                path = std::move(p);
        }
        return path;
    }

  public:
    static constexpr auto model = "v5_4_001";
    CpuSearch(const CpuSearch&) = delete;
    CpuSearch(const std::string& folder, int n, bool one) : CpuSearch(n, one) {
        fs::path dir(folder);
        if (n == 5) {
            add<IntSum>(dir / "nnue5.bin", {640, 1.04f, .45f, .6f, .2f, .9f, .48f, false, 32});
            add<ReverseSum>(dir / "reverse5.bin", {640, 1.06f, .45f, .70f, 0, 1.4f, .45f, false, 32});
            add<IntSum>(dir / "second5.bin", {640, 1.04f, .45f, .6f, .2f, .9f, .48f, false, 32});
            add<ReverseSum>(dir / "return5.bin", {640, 1.14f, .40f, .35f, .65f, 1.6f, .58f, false, 3});
        } else if (n == 6) {
            using Network = LocalPair<64, 32, true>;
            group<Network>(dir / "grid6.bin", {{320, 1.14f, .48f, .93f, .6f, 1.65f, .48f, false, 32},
                                               {320, 1.10f, .35f, 0, 0, 1.f, .48f, false, 32}});
            group<Network>(dir / "teacher6.bin", {{320, 1.06f, .65f, .85f, .35f, 1.4f, .48f, false, 32},
                                                  {320, 1.10f, .35f, 0, 0, 1.f, .48f, false, 32}});
        } else if (n > 6) {
            group<LocalPair<64, 32, true, true>>(dir / "shared.bin",
                                                 {{192, 1.18f, .48f, .4f, .7f, 1.6f, .48f, false, 32},
                                                  {192, 1.06f, .65f, .85f, .35f, 1.4f, .48f, false, 32}});
            group<LocalPair<64, 64, false, true>>(dir / "dual.bin",
                                                  {{160, 1.14f, .48f, .93f, .6f, 1.65f, .48f, false, 32},
                                                   {160, 1.10f, .35f, 0, 0, 1.f, .48f, false, 32}});
        }
    }
    // The caller verifies the final path and handles proof search.
    std::pair<std::string, std::string> route(const std::vector<int>& v, const std::string& cycle,
                                              const Report& report = {}) {
        auto b = g.parse(v);
        if (attempts.empty() || !g.solvable(b))
            throw std::invalid_argument("unsupported board");
        if (!g.md(b))
            return {"", "goal"};
        int limit = cycle.empty() ? 4 * g.md(b) + 200 : int(cycle.size()) - 2;
        if (limit < 1)
            throw std::invalid_argument("invalid cycle");
        auto path = search(b, limit, report);
        if (!path.empty())
            return {std::move(path), g.n == 5 ? "nnue" : "incremental"};
        if (!cycle.empty())
            return {cycle, "cycle"};
        // A short constructive prefix breaks the symmetry of repetitive layouts.
        path = construct(g, b);
        const int k = 3 * g.n;
        if (int(path.size()) > k + 2) {
            g.replay(b, path.substr(0, k));
            auto tail = search(b, int(path.size()) - k - 2);
            if (!tail.empty()) {
                path.replace(k, std::string::npos, tail);
                return {std::move(path), "restart"};
            }
        }
        return {std::move(path), "construct"};
    }
};
} // namespace fourth
