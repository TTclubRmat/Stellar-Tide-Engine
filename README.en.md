# Stellar Tide Engine

[简体中文](README.md) · **English**

**Local sliding puzzle solver for Windows x64** · C++20 · AVX2 · Direct3D 11 · [USPI 1.0](https://github.com/TTclubRmat/USPI/blob/main/README.en.md)

Stellar Tide runs offline through [S.T Puzzle Solver](https://github.com/TTclubRmat/ST-Puzzle-Solver/blob/main/README.en.md) or any USPI client. The release includes the current 5.5 engine, 5.4 for compatibility and a standalone set of 5.5 inference weights.

[Download engines and weights](https://github.com/TTclubRmat/Stellar-Tide-Engine/releases/tag/v5.5.0) · [How the solver works](https://github.com/TTclubRmat/Stellar-Tide-Engine/blob/main/docs/algorithms.en.md) · [Weights and file formats](https://github.com/TTclubRmat/Stellar-Tide-Engine/blob/main/weights/README.en.md)

## Run the engine

Use Windows 10 or 11 x64 and an AVX2-capable processor. Optional GPU inference requires Direct3D feature level 11.0. Both engines can run entirely on the CPU. No Python, CUDA or .NET installation is required.

1. Extract the engine ZIP. Keep `Models` and `slide4.db` next to the executable.
2. In a USPI client, select `Engines/5.5/Stellar Tide Engine 5.5.exe` or `Engines/5.4/Stellar Tide Engine 5.4.exe`. The engine communicates over standard input and output. When launched on its own, it waits for requests.
3. Each engine already includes its matching weights. To import a separate 5.5 model, extract the weights ZIP and load the `.stmodel` file through the 5.5 engine.

| Board | Method | Result |
|---|---|---|
| 3×3 | Breadth-first search from the goal | A shortest path once exact search finishes |
| 4×4 | Additive pattern databases and iterative deepening | A shortest path once exact search finishes |
| 5×5 to 10×10 | Multiple neural-guided beam searches, local path shortening and a separate bounded proof search | A verified path and bounds. The engine certifies optimality only when the bounds meet. |

The CPU is the default. With a GPU selected, the engine evaluates batches on the GPU while CPU search continues. Speed depends on the hardware and driver. All candidates go through a full replay, including on stop or timeout. If you provide a valid `incumbent`, the returned path will be at least as short. Time limits are cooperative. A device call or worker shutdown can add a short delay. Proofs of optimality on large boards may exceed the available time.

## Send your first requests

Open PowerShell in the directory where you extracted the 5.5 package. Each input line is a JSON object. You may receive `progress` notifications before the final response. Match each response to its request by `id`.

```powershell
@(
  '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"1.0"}}'
  '{"jsonrpc":"2.0","id":2,"method":"solve","params":{"board":{"width":3,"height":3,"tiles":[1,2,3,4,0,8,7,6,5]},"maxSolutions":2}}'
) | & ".\Engines\5.5\Stellar Tide Engine 5.5.exe"
```

This board has two shortest paths of six moves, `DRULDR` and `RDLURD`. Each letter moves the **blank** by one cell. The order of the paths can vary.

## Build from source

Install PowerShell 7, the Visual Studio 2022 Desktop development with C++ workload and the Windows SDK. Include `fxc.exe`, the resource compiler and the D3DKMT headers. Run the following command at the repository root.

```powershell
pwsh -File ./build.ps1
```

The script verifies 46 weight files, compiles six groups of compute shaders, generates the 4×4 pattern database from the puzzle rules and builds both 5.5 and 5.4 under `out/Engines/`. A regular Git clone includes the model weights and JSON header. The build is independent of private repositories and training tools.

Optional tests and packaging use the Python 3.10+ standard library. The tests run against temporary copies and exercise the CPU, advertised GPUs, cancellation, time limits, incumbent preservation, multiple shortest paths and model export and import.

```powershell
python tests/protocol.py out
python package.py
```

The packager writes to `dist/`. It selects files from the build manifest and excludes locally imported models.

## Licensing and scope

- The engine, algorithms, compute shaders and build scripts use [AGPL-3.0-only](https://github.com/TTclubRmat/Stellar-Tide-Engine/blob/v5.5.0/LICENSE).
- The bundled weights and inference lookup tables use [Apache-2.0](https://github.com/TTclubRmat/Stellar-Tide-Engine/blob/v5.5.0/weights/LICENSE). The third-party JSON library retains its MIT license. See [NOTICE](NOTICE.md).
- This repository covers the Windows USPI engine. The web backend, experimental variants, training code, sample generators, datasets and training state are excluded.
