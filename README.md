# NIB: Nibble-Tree Context Mixing That Outperforms ZPAQ on the Silesia Corpus
Andres Sebastian Pirolo, 2026. Version 1.0. Concept DOI: https://doi.org/10.5281/zenodo.25739588

A lossless compressor in one C++17 file, without libraries. Single thread, no prior data:

| | xz -9e | RAR -m5 | ZPAQ -m5 | NIB 1.3 |
|---|---|---|---|---|
| Silesia corpus (211.9 MB) | 48.46 MB | 53.12 MB | 39.11 MB | **36.68 MB** |

Smaller than ZPAQ on 12 of 12 files. Baseline JPEG photographs shrink by about 22% and are restored exactly.

## Build
Linux x86-64: `g++ -O3 -mavx2 -std=c++17 -pthread code/nib_fusion_v1_3.cpp -o nib`

Android (Termux or Cxxdroid) and ARM64: `clang++ -O3 -march=armv8.2-a -std=c++17 -pthread code/nib_fusion_v1_3.cpp -o nib`

## Use
`./nib c input output.nf` compresses; `./nib d output.nf restored` restores.

`./nib ct cartridge input output.nf` and `./nib dt cartridge output.nf restored` use a cartridge.

Files above 4 MB need about 1.5 GB of memory. Speed is about 0.2 MB/s in both directions. Research prototype: do not keep the only copy of any data in this format.

## Contents
- Manuscript in PDF, with its source in `latex/`.
- `code/`: the compressor, an earlier version (`nib_v0_7_float.cpp`) and the test scripts as run; adjust their paths.
- `results/`: raw results. In `short_texts.json`, "frio" means without a cartridge and "cartucho" means with one.
- `figures/`: `python code/make_figures.py results figures`.

## Contributing
See `CONTRIBUTING.md`. Wanted: progressive JPEG, speed, smaller tables, tests on real ARM64 devices.

## License
Manuscript, its LaTeX source, tables and figures: CC BY-NC-ND 4.0. Code and data: PolyForm Noncommercial 1.0.0. This is source-available software, not open source. Commercial licenses: andrespirolo@gmail.com
