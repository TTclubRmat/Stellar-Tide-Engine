// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "batch4.h"
#include "ida.h"
#include "construct.h"
#include "three.h"
#include "optimal4.h"
#include <memory>
#include <tuple>

namespace fourth {
class Engine {
    Grid g;
    std::unique_ptr<Exact3> small;
    std::unique_ptr<Tables4> compact;
    std::unique_ptr<Region4> four;
    using Parallel = Split4<Batch4<16, false>>;
    std::unique_ptr<Parallel> parallel;
    std::unique_ptr<Cover> cover;

    Board parse(const std::vector<int>& a) const {
        Board s = g.parse(a);
        if (!g.solvable(s))
            throw std::invalid_argument("unsolvable");
        return s;
    }
    void validate(Board s, const std::string& path) const {
        g.replay(s, path);
        if (g.md(s))
            throw std::invalid_argument("invalid path");
    }

  public:
    Engine(int n, const std::string& file, bool single = false) : g(n) {
        if (n == 3)
            small = std::make_unique<Exact3>(g);
        else if (n == 4 && (file.empty() || std::filesystem::path(file).filename() == "slide4.db"))
            compact = std::make_unique<Tables4>(file);
        else if (n == 4) {
            four = std::make_unique<Region4>(file);
            parallel = std::make_unique<Parallel>(
                *four, g, single ? 1u : std::clamp(std::thread::hardware_concurrency(), 1u, 16u));
        } else if (!file.empty())
            cover = std::make_unique<Cover>(n, file);
    }
    using Answer = std::tuple<std::string, int, uint64_t>;
    Answer prove(const std::vector<int>& a, uint64_t budget, const std::string& upper) const {
        auto s = parse(a);
        if (!g.md(s))
            return {"", 0, 0};
        if (small) {
            auto path = small->solve(g, s);
            validate(s, path);
            return {path, int(path.size()), 0};
        }
        if (compact) {
            Exact4 search(*compact, g);
            auto path = search.solve(s);
            validate(s, path);
            return {path, int(path.size()), search.nodes};
        }
        if (four) {
            auto [path, nodes] = parallel->solve(s, 1000);
            validate(s, path);
            return {path, int(path.size()), nodes};
        }
        if (!upper.empty())
            validate(s, upper);
        Search search(g, cover.get());
        int lower = search.prove(s, upper.empty() ? 100000 : int(upper.size()), budget);
        if (!search.moves.empty())
            validate(s, search.moves);
        return {search.moves, lower, search.nodes};
    }
    std::string cycle(const std::vector<int>& a) const { return ThreeCycle(g).candidate(parse(a)); }
    std::string finish(const std::vector<int>& a, std::string path, int span, uint64_t cap,
                       int stride) const {
        if (stride < 1 || span < 0)
            throw std::invalid_argument("path window");
        auto start = parse(a);
        if (path.empty() && g.md(start))
            path = construct(g, start);
        validate(start, path);
        if (span > 0 && cap > 0) {
            path = shorten(g, start, std::move(path), span, cap, stride);
            validate(start, path);
        }
        return path;
    }
};
} // namespace fourth
