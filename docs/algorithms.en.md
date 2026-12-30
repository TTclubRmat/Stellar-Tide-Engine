# How the solver works

[简体中文](algorithms.md) · **English**

Follow one `solve` request from the [USPI interface](../src/uspi.h) to the [parallel search workers](../src/main.cpp).

## From a board to distance bounds

[Grid](../src/core/board.h) checks dimensions, the tile permutation and solvability parity. The Manhattan distance excludes the blank. For tiles already in their goal row but in the wrong relative order, the longest increasing subsequence gives the largest set that can stay in that row. Every remaining tile must leave and return. The solver adds this cost to the lower bound and applies the same reasoning to columns.

The solver replays an incumbent from the initial board and checks that it reaches the goal. An invalid route results in a parameter error. Without an incumbent, the [constructive solver](../src/core/construct.h) fixes rows and columns in layers, tracking the blank and one or two target tiles at a time to establish an upper bound. The upper bound is null until a valid path exists. Progress notifications and final responses include only replayed paths.

## Search and proof

- **3×3** uses [reverse BFS](../src/core/exact.h) to build a table from the goal. Following edges that decrease the distance by one recovers a shortest path.
- **4×4** uses [pattern databases](../src/core/optimal4.h) and [iterative deepening](../src/core/parallel4.h). During the build, [tables.cpp](../src/tables.cpp) enumerates abstract boards and computes move costs directly from the puzzle rules.
- **5×5 to 10×10** uses a separate [IDA* search](../src/core/ida.h) with an admissible lower bound to prove optimality. When time runs out, the engine reports only the bound it has proved. Neural estimates guide candidate selection and ordering. They cannot certify a bound.
- [Special three-cycles](../src/core/three.h) and [inverse permutations](../src/core/inverted.h) supply additional candidates. To shorten part of a path, the solver relabels the end of a window as the goal and searches for a shorter connection within a fixed budget.

## Neural inference

The [5.5 configuration](../src/core/nextgen/cpu.h) and [5.4 configuration](../src/core/cpu_search.h) share the [beam search implementation](../src/core/native_beam.h). Each layer retains a limited set of states with incremental distances and parent indices for path reconstruction. Branches can differ in network, beam width, scoring weights and board orientation. The 5×5 solver uses an [incremental accumulator network](../src/core/intsum.h). Larger boards use [incremental local features](../src/core/packed.h).

The GPU implementation combines [gpu.h](../src/gpu.h) and [inference.hlsl](../src/inference.hlsl). It enumerates rendering adapters, selects compute shaders by board size and evaluates candidates in batches. The CPU handles deduplication, search control, path reconstruction and independent replay. The GPU branch may find a shorter, equal or longer route than the CPU branch.

## Cancellation and multiple paths

Workers check a stop flag and a monotonic clock at depth changes or fixed node intervals. The stop acknowledgment is separate from the final response to the original solve request. If search stops before finding any path and no incumbent was provided, the engine returns an empty set. An empty set alone does not establish that the board is unsolvable.

Once the optimal length is proved, the engine can enumerate distinct paths of that length. It uses the full UDLR string for deduplication. On 3×3 boards it prunes using exact distances. For other sizes it uses admissible lower bounds and an additional node budget. Returning one path leaves open the possibility of other shortest paths.
