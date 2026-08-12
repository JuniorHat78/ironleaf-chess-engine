# ironleaf

Standalone C++20 UCI chess engine and differential perft / Stockfish benchmark harness.

## Layout

- `src/chess.{hpp,cpp}` — board representation, move generation, and perft
- `src/engine.{hpp,cpp}` — search and evaluation
- `src/main.cpp` — UCI protocol entrypoint
- `tools/differential_perft.py` — node-by-node perft verification against Stockfish 17.1
- `build.ps1` — GCC C++20 build script (`-O3 -march=native -flto` in Release)

## Build & Verify

```powershell
# Build Release binary -> build/ironleaf.exe
.\build.ps1 -Configuration Release

# Build Debug binary
.\build.ps1 -Configuration Debug
```

See [STOCKFISH.md](STOCKFISH.md) for the reference Stockfish 17.1 binary metadata used in differential perft and strength testing.
