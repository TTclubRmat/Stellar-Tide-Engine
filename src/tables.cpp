// SPDX-License-Identifier: AGPL-3.0-only
#include "core/optimal4.h"

// Deterministic pattern databases for admissible bounds on the 15-puzzle.
int wmain(int argc, wchar_t** argv) {
    if (argc != 2)
        return 2;
    try {
        slide::Tables4{}.save(argv[1]);
        return 0;
    } catch (const std::exception& err) {
        std::cerr << err.what() << '\n';
        return 1;
    }
}
