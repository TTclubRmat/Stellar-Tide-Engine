# Stellar Tide inference weights

[简体中文](README.md) · **English**

[Download the 5.5 weights](https://github.com/TTclubRmat/Stellar-Tide-Engine/releases/download/v5.5.0/Stellar-Tide-5.5-weights.zip) · [File checksums](https://github.com/TTclubRmat/Stellar-Tide-Engine/blob/v5.5.0/weights/SHA256SUMS) · [Engine guide](https://github.com/TTclubRmat/Stellar-Tide-Engine/blob/main/README.en.md)

[Apache-2.0](LICENSE) · Copyright © 2026 TTclubRmat and contributors.

These are the numerical weights and lookup tables used by Stellar Tide Engine for Windows. The 5.5 release is the primary model. The source repository also contains the matching model for the 5.4 engine. The 5.5 standalone weights archive contains one importable `.stmodel` file.

| ID | Layout | Files | Use |
|---|---|---:|---|
| v5_5_001 | 5.5 | 28 | 5×5 to 10×10, including the wide and fresh 6×6 components |
| v5_4_001 | 5.4 | 18 | 5×5 to 10×10 compatibility |

The engine selects the relevant submodels for each size and device. The `cpu` directory is the historical name of the packed layout. Both CPU inference and D3D11 compute read it. The 3×3 and 4×4 solvers do not need learned estimates.

## Format

Raw files hold little-endian 32-bit floating-point values. A model consists of the complete set listed for its ID in `weights/SHA256SUMS`. The `.inv` files supply paired inverse-view parameters and the `.lut` files contain size-specific inference lookup tables. Keep all companion files together.

The importable package starts with eight ASCII bytes `STPM0001`, then one **binary** byte with decimal value 55 or 54, followed by the raw sections in ascending ASCII filename order. The package contains only the header and numerical data. Exact file names and byte counts are defined by [layout()](https://github.com/TTclubRmat/Stellar-Tide-Engine/blob/v5.5.0/src/model.h). The loader checks the version, lengths, numerical ranges and end of file. Use the engine's `model.export` and `model.import` methods for interchange.

## Scope

These formats are specific to Stellar Tide. USPI places no architecture constraint on other engines. Neural guidance is heuristic and can produce longer solutions than the true minimum. This distribution contains no optimizer state, training datasets, data generators or training programs.
