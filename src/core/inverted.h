// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "board.h"
namespace fourth {
using namespace slide;

// Swap source and target. The cell with no label gives the new target blank.
inline Board inverted(const Grid& g, const Board& s) {
    Board x;
    x.b = g.m - 1;
    for (int i = 0; i < g.m; i++)
        if (int t = s.a[i])
            x.a[t - 1] = Byte(i + 1);
    return x;
}
inline std::string undo(std::string path) {
    std::reverse(path.begin(), path.end());
    for (char& d : path)
        d = dirs[(std::find(dirs, dirs + 4, d) - dirs) ^ 1];
    return path;
}
} // namespace fourth
