"""Compare Ironleaf's legal move tree with the supplied Stockfish binary.

The script uses Stockfish only as an offline test oracle. It constructs deterministic
random game prefixes from Stockfish's own perft-1 move list, then compares deeper
perft totals. No engine search or match games are run.
"""

from __future__ import annotations

import argparse
import random
import re
import subprocess
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
IRONLEAF = ROOT / "build" / "ironleaf.exe"
STOCKFISH = ROOT / "stockfish-windows-x86-64-avx2.exe"
MOVE_LINE = re.compile(r"^([a-h][1-8][a-h][1-8][nbrq]?):\s+\d+$")


class UciProcess:
    def __init__(self, executable: Path) -> None:
        self.process = subprocess.Popen(
            [str(executable)],
            cwd=ROOT,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            bufsize=1,
        )
        self.send("uci")
        self.read_until(lambda line: line == "uciok")
        self.send("isready")
        self.read_until(lambda line: line == "readyok")

    def send(self, command: str) -> None:
        assert self.process.stdin is not None
        self.process.stdin.write(command + "\n")
        self.process.stdin.flush()

    def read_until(self, predicate) -> list[str]:
        assert self.process.stdout is not None
        lines: list[str] = []
        while True:
            line = self.process.stdout.readline()
            if line == "":
                raise RuntimeError("Engine exited unexpectedly")
            line = line.strip()
            lines.append(line)
            if predicate(line):
                return lines

    def perft(self, moves: list[str], depth: int) -> tuple[int, list[str]]:
        command = "position startpos"
        if moves:
            command += " moves " + " ".join(moves)
        self.send(command)
        self.send(f"go perft {depth}")
        lines = self.read_until(lambda line: line.startswith("Nodes searched:"))
        root_moves = [match.group(1) for line in lines if (match := MOVE_LINE.match(line))]
        for line in reversed(lines):
            if line.startswith("Nodes searched:"):
                return int(line.split(":", 1)[1]), root_moves
            if line.startswith("nodes "):
                return int(line.split()[1]), root_moves
        raise RuntimeError(f"No node count in output: {lines!r}")

    def close(self) -> None:
        if self.process.poll() is None:
            self.send("quit")
            self.process.wait(timeout=5)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--ironleaf", type=Path, default=IRONLEAF)
    parser.add_argument("--stockfish", type=Path, default=STOCKFISH)
    parser.add_argument("--positions", type=int, default=24)
    parser.add_argument("--depth", type=int, default=3)
    parser.add_argument("--seed", type=int, default=20260812)
    args = parser.parse_args()

    ironleaf_path = args.ironleaf.resolve()
    stockfish_path = args.stockfish.resolve()
    if not ironleaf_path.exists():
        raise SystemExit(f"Ironleaf executable not found: {ironleaf_path}")
    if not stockfish_path.exists():
        raise SystemExit(f"Stockfish executable not found: {stockfish_path}")

    rng = random.Random(args.seed)
    ironleaf = UciProcess(ironleaf_path)
    stockfish = UciProcess(stockfish_path)
    moves: list[str] = []
    try:
        for index in range(args.positions):
            sf_nodes, legal = stockfish.perft(moves, args.depth)
            our_nodes, _ = ironleaf.perft(moves, args.depth)
            label = "startpos" if not moves else f"ply {len(moves)} ({moves[-1]})"
            if sf_nodes != our_nodes:
                print(f"FAIL {index + 1:02d} {label}: Ironleaf={our_nodes}, Stockfish={sf_nodes}")
                print("moves " + " ".join(moves))
                return 1
            print(f"PASS {index + 1:02d} {label}: {our_nodes} nodes")

            # Stockfish emits the legal root moves as part of perft. Restart from a
            # fresh game if this deterministic walk reaches a terminal position.
            if not legal:
                moves = []
            else:
                moves.append(rng.choice(legal))
                if len(moves) >= 100:
                    moves = []
    finally:
        ironleaf.close()
        stockfish.close()
    print(f"Differential perft passed: {args.positions} positions at depth {args.depth}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
