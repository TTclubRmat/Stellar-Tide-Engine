// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../cpu_search.h"

namespace fourth {
class NextCpu final : public CpuSearch {
  public:
    static constexpr auto model = "v5_5_001";
    NextCpu(const fs::path& dir, int n, bool single, float seconds = .87f) : CpuSearch(n, single) {
        if (n < 5)
            return;
        constexpr int widths[] = {3072, 1152, 768, 640, 480, 352};
        const int w = widths[n - 5];
        auto transposed = [](Params p) {
            p.transpose = true;
            return p;
        };
        Params a{w, 1.10f, .35f, 0, 0, 1.f, .48f, false, 32, false, seconds};
        Params b{w, 1.06f, .65f, .85f, .35f, 1.4f, .48f, false, 32, false, seconds};
        Params h{w, 1.06f, .56f, .96f, .25f, 1.5f, .18f, false, 39, false, seconds};
        Params d{w, 1.14f, .48f, .93f, .6f, 1.65f, .48f, false, 32, false, seconds};
        Params strong{w, 1.18f, .86f, .94f, .22f, 1.4f, .30f, false, 53, false, seconds};
        if (n == 5) {
            add<IntSum>(dir / "guide5.bin",
                        {w, 1.04f, .45f, .6f, .2f, .9f, .48f, false, 32, false, seconds});
            add<ReverseSum>(dir / "reverse5.bin",
                            {w, .98f, .95f, .91f, .15f, 1.15f, .65f, false, 7, false, seconds});
            add<IntSum>(dir / "kept5.bin", a);
            add<IntSum>(dir / "control5.bin", b);
        } else if (n == 6) {
            group<LocalPair<64, 64, true>>(dir / "wide6.bin", {transposed(a), b});
            add<LocalPair<64, 32, true>>(dir / "control6.bin", b);
            add<LocalPair<64, 32, true>>(dir / "fresh6.bin", transposed(h));
        } else {
            using Network = LocalPair<64, 32, true, true>;
            Params j{w, 1.02f, .42f, .94f, -.2f, 1.f, .55f, false, 47, false, seconds};
            const auto net = dir / "keptL.bin";
            if (n == 7)
                group<Network>(net, {a, transposed(a), h, j});
            if (n == 8)
                group<Network>(net, {d, transposed(b), j, transposed(j)});
            if (n == 9)
                group<Network>(net, {a, transposed(a), h, transposed(h)});
            if (n == 10)
                group<Network>(net, {a, transposed(a), transposed(b), strong});
        }
    }
};
} // namespace fourth
