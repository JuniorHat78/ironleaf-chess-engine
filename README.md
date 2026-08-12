# Ironleaf

Ironleaf is an independent C++20 chess engine and a reproducible local benchmark
project. The supplied Stockfish 17.1 executable is used only as a match opponent and
offline correctness oracle; Ironleaf never calls it while choosing a move.

## Build and verify

```powershell
.\build.ps1 -Configuration Release
.\build\ironleaf.exe --selftest
.\.venv\Scripts\python.exe .\tools\differential_perft.py --positions 24 --depth 3
```

The build is intentionally a direct GCC invocation because this machine does not
currently have CMake. Generated binaries stay in `build/`.

## UCI

Run `build\ironleaf.exe` and communicate through the standard UCI protocol. Ironleaf
supports `position`, timed/fixed-depth/fixed-node `go` commands, `stop`, `ucinewgame`,
and configurable hash size.

Useful standalone checks:

```powershell
.\build\ironleaf.exe --bench
.\build\ironleaf.exe --perft 5
```

## Match harness

The harness uses `python-chess` as an independent referee. Its environment is local
to this repository:

```powershell
python -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements.txt
```

A deliberately small smoke match:

```powershell
.\.venv\Scripts\python.exe .\tools\benchmark.py --skills 0 --games-per-level 2 --movetime-ms 25 --max-plies 120
```

Benchmark outputs are written under `results/` as PGN, JSON, CSV, and a manifest that
captures binary hashes and settings. Timed matches run sequentially by design so
other games do not distort CPU-time fairness.

## GitHub Actions

`Engine correctness` builds on Ubuntu, runs the fixed perft suite, compares 48
deterministic positions against the official Stockfish 17.1 release, and records a
search benchmark. `Stockfish strength ladder` is manually dispatchable and splits
paired games across four isolated runners before producing a combined report.

The reference executable in this workspace is never committed or uploaded. Linux
workflows download the matching official Stockfish 17.1 AVX2 release for each run.
