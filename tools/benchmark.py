"""Reproducible UCI match harness for Ironleaf versus Stockfish.

The harness owns experiment orchestration and uses python-chess as an independent
rules/referee implementation. Timed matches intentionally default to one worker so
the two engines are not competing with unrelated games for CPU time.
"""

from __future__ import annotations

import argparse
import csv
import hashlib
import json
import math
import os
import platform
import queue
import subprocess
import sys
import threading
import time
from dataclasses import asdict, dataclass
from datetime import datetime, timezone
from pathlib import Path
from typing import Any

import chess
import chess.pgn


ROOT = Path(__file__).resolve().parents[1]
DEFAULT_BOT = ROOT / "build" / "ironleaf.exe"
DEFAULT_STOCKFISH = ROOT / "stockfish-windows-x86-64-avx2.exe"

# Each line is deliberately short: both engines still have to play the chess. Pairing
# every line with colors reversed removes most opening-specific color bias.
OPENINGS: list[tuple[str, list[str]]] = [
    ("Start position", []),
    ("Open Game", "e2e4 e7e5 g1f3 b8c6 f1b5".split()),
    ("Sicilian", "e2e4 c7c5 g1f3 d7d6 d2d4 c5d4 f3d4".split()),
    ("French", "e2e4 e7e6 d2d4 d7d5 b1c3".split()),
    ("Caro-Kann", "e2e4 c7c6 d2d4 d7d5 b1c3".split()),
    ("Queen's Gambit", "d2d4 d7d5 c2c4 e7e6 b1c3 g8f6".split()),
    ("Slav", "d2d4 d7d5 c2c4 c7c6 g1f3 g8f6".split()),
    ("King's Indian", "d2d4 g8f6 c2c4 g7g6 b1c3 f8g7".split()),
    ("Nimzo-Indian", "d2d4 g8f6 c2c4 e7e6 b1c3 f8b4".split()),
    ("English", "c2c4 e7e5 b1c3 g8f6 g2g3".split()),
    ("Reti", "g1f3 d7d5 g2g3 g8f6 f1g2".split()),
    ("Scandinavian", "e2e4 d7d5 e4d5 d8d5 b1c3".split()),
    ("Dutch", "d2d4 f7f5 g2g3 g8f6 f1g2".split()),
    ("Four Knights", "e2e4 e7e5 g1f3 b8c6 b1c3 g8f6".split()),
    ("Queen's Indian", "d2d4 g8f6 c2c4 e7e6 g1f3 b7b6".split()),
    ("Modern", "e2e4 g7g6 d2d4 f8g7 b1c3 d7d6".split()),
]


@dataclass
class PlyRecord:
    ply: int
    side: str
    move: str
    elapsed_ms: float
    score_cp: int | None
    depth: int | None
    nodes: int | None


@dataclass
class GameRecord:
    level: int | None
    elo: int | None
    opening: str
    bot_color: str
    result: str
    bot_score: float
    termination: str
    plies: int
    duration_seconds: float
    moves: list[PlyRecord]
    error: str | None = None


@dataclass
class EngineMove:
    move: chess.Move
    score_cp: int | None
    depth: int | None
    nodes: int | None


class UciEngine:
    """Small synchronous UCI driver with hard wall-clock protocol timeouts."""

    def __init__(self, executable: Path, *, startup_timeout: float = 15.0) -> None:
        creationflags = subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0
        self.process = subprocess.Popen(
            [str(executable)],
            cwd=executable.parent,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            bufsize=1,
            creationflags=creationflags,
        )
        self.lines: queue.Queue[str | None] = queue.Queue()
        self.reader = threading.Thread(target=self._read_output, daemon=True)
        self.reader.start()
        self.options: set[str] = set()
        self.game_token: object | None = None

        self.send("uci")
        startup = self.read_until(lambda line: line == "uciok", startup_timeout)
        for line in startup:
            if line.startswith("option name ") and " type " in line:
                self.options.add(line[len("option name "):].split(" type ", 1)[0])
        self.ready(startup_timeout)

    def _read_output(self) -> None:
        assert self.process.stdout is not None
        try:
            for line in self.process.stdout:
                self.lines.put(line.rstrip("\r\n"))
        finally:
            self.lines.put(None)

    def send(self, command: str) -> None:
        if self.process.poll() is not None:
            raise RuntimeError(f"engine exited with code {self.process.returncode}")
        assert self.process.stdin is not None
        self.process.stdin.write(command + "\n")
        self.process.stdin.flush()

    def read_until(self, predicate, timeout: float) -> list[str]:
        deadline = time.monotonic() + timeout
        output: list[str] = []
        while True:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError(f"UCI timeout; recent output: {output[-8:]!r}")
            try:
                line = self.lines.get(timeout=remaining)
            except queue.Empty as exc:
                raise TimeoutError(f"UCI timeout; recent output: {output[-8:]!r}") from exc
            if line is None:
                raise RuntimeError(f"engine exited with code {self.process.poll()}; output: {output[-8:]!r}")
            output.append(line)
            if predicate(line):
                return output

    def ready(self, timeout: float = 10.0) -> None:
        self.send("isready")
        self.read_until(lambda line: line == "readyok", timeout)

    def configure(self, requested: dict[str, Any]) -> None:
        for name, value in requested.items():
            if name not in self.options:
                continue
            command = f"setoption name {name}"
            if value is not None:
                if isinstance(value, bool):
                    value = str(value).lower()
                command += f" value {value}"
            self.send(command)
        self.ready()

    def new_game(self, token: object) -> None:
        if token is self.game_token:
            return
        self.send("ucinewgame")
        self.ready()
        self.game_token = token

    @staticmethod
    def _parse_info(lines: list[str], side: chess.Color) -> tuple[int | None, int | None, int | None]:
        score: int | None = None
        depth: int | None = None
        nodes: int | None = None
        for line in lines:
            if not line.startswith("info "):
                continue
            tokens = line.split()
            for index, token in enumerate(tokens[:-1]):
                try:
                    if token == "depth":
                        depth = int(tokens[index + 1])
                    elif token == "nodes":
                        nodes = int(tokens[index + 1])
                    elif token == "score" and index + 2 < len(tokens):
                        kind, value = tokens[index + 1], int(tokens[index + 2])
                        if kind == "cp":
                            score = value
                        elif kind == "mate":
                            score = (100_000 - abs(value)) * (1 if value > 0 else -1)
                except ValueError:
                    continue
        # UCI scores are already from the side-to-move perspective. The argument is
        # retained to make that convention explicit at the call site.
        del side
        return score, depth, nodes

    def play(self, board: chess.Board, move_time_ms: int, token: object) -> EngineMove:
        self.new_game(token)
        self.send(f"position fen {board.fen()}")
        self.send(f"go movetime {move_time_ms}")
        timeout = max(5.0, move_time_ms / 1000.0 * 5.0)
        lines = self.read_until(lambda line: line.startswith("bestmove "), timeout)
        best = lines[-1].split()
        if len(best) < 2 or best[1] in {"0000", "(none)"}:
            raise RuntimeError(f"engine returned no move: {lines[-1]!r}")
        move = chess.Move.from_uci(best[1])
        score, depth, nodes = self._parse_info(lines, board.turn)
        return EngineMove(move=move, score_cp=score, depth=depth, nodes=nodes)

    def clear_hash(self) -> None:
        if "Clear Hash" in self.options:
            self.configure({"Clear Hash": None})

    def close(self) -> None:
        if self.process.poll() is not None:
            return
        try:
            self.send("quit")
            self.process.wait(timeout=5)
        except (OSError, RuntimeError, subprocess.TimeoutExpired):
            self.process.kill()
            self.process.wait(timeout=5)


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest().upper()


def git_revision() -> str | None:
    try:
        return subprocess.check_output(
            ["git", "rev-parse", "HEAD"], cwd=ROOT, text=True, stderr=subprocess.DEVNULL
        ).strip()
    except (OSError, subprocess.CalledProcessError):
        return None


def opening_board(moves: list[str]) -> chess.Board:
    board = chess.Board()
    for text in moves:
        move = chess.Move.from_uci(text)
        if move not in board.legal_moves:
            raise ValueError(f"Illegal opening move {text!r} after {board.fen()}")
        board.push(move)
    return board


def result_for_forfeit(bot_color: chess.Color, loser: chess.Color) -> tuple[str, float]:
    winner = not loser
    result = "1-0" if winner == chess.WHITE else "0-1"
    return result, 1.0 if winner == bot_color else 0.0


def play_game(
    bot: UciEngine,
    opponent: UciEngine,
    *,
    opening_name: str,
    opening_moves: list[str],
    bot_color: chess.Color,
    move_time_ms: int,
    max_plies: int,
    level: int | None,
    elo: int | None,
    game_number: int,
    opponent_name: str,
) -> tuple[GameRecord, chess.pgn.Game]:
    board = opening_board(opening_moves)
    initial_plies = board.ply()
    game = chess.pgn.Game()
    game.headers["Event"] = "Ironleaf benchmark"
    game.headers["Site"] = "Local"
    game.headers["Date"] = datetime.now().strftime("%Y.%m.%d")
    game.headers["Round"] = str(game_number)
    game.headers["White"] = "Ironleaf candidate" if bot_color == chess.WHITE else opponent_name
    game.headers["Black"] = "Ironleaf candidate" if bot_color == chess.BLACK else opponent_name
    game.headers["Opening"] = opening_name
    game.headers["StockfishSkill"] = str(level) if level is not None else "Elo mode"
    if elo is not None:
        game.headers["StockfishElo"] = str(elo)

    node = game
    # Retain opening moves in the PGN before adding engine-generated moves.
    replay = chess.Board()
    for text in opening_moves:
        node = node.add_variation(chess.Move.from_uci(text))
        replay.push(chess.Move.from_uci(text))

    records: list[PlyRecord] = []
    start = time.perf_counter()
    termination = ""
    error: str | None = None
    result = "1/2-1/2"
    bot_score = 0.5
    game_token = object()

    while not board.is_game_over(claim_draw=True) and board.ply() - initial_plies < max_plies:
        side = board.turn
        engine = bot if side == bot_color else opponent
        before = time.perf_counter()
        try:
            played = engine.play(board, move_time_ms, game_token)
            elapsed = (time.perf_counter() - before) * 1000.0
            if played.move not in board.legal_moves:
                raise RuntimeError(f"illegal move {played.move}")
        except Exception as exc:  # Engine crashes/timeouts are match results, not harness crashes.
            result, bot_score = result_for_forfeit(bot_color, side)
            termination = "engine forfeit"
            error = f"{type(exc).__name__}: {exc}"
            break

        records.append(
            PlyRecord(
                ply=board.ply() + 1,
                side="white" if side == chess.WHITE else "black",
                move=played.move.uci(),
                elapsed_ms=round(elapsed, 3),
                score_cp=played.score_cp,
                depth=played.depth,
                nodes=played.nodes,
            )
        )
        board.push(played.move)
        node = node.add_variation(played.move)

    if not termination:
        outcome = board.outcome(claim_draw=True)
        if outcome is None:
            result = "1/2-1/2"
            bot_score = 0.5
            termination = "maximum plies"
        else:
            result = outcome.result()
            termination = outcome.termination.name.lower().replace("_", " ")
            if outcome.winner is None:
                bot_score = 0.5
            else:
                bot_score = 1.0 if outcome.winner == bot_color else 0.0

    game.headers["Result"] = result
    game.headers["Termination"] = termination
    duration = time.perf_counter() - start
    return (
        GameRecord(
            level=level,
            elo=elo,
            opening=opening_name,
            bot_color="white" if bot_color == chess.WHITE else "black",
            result=result,
            bot_score=bot_score,
            termination=termination,
            plies=len(records),
            duration_seconds=round(duration, 3),
            moves=records,
            error=error,
        ),
        game,
    )


def summarize(records: list[GameRecord]) -> dict[str, Any]:
    scores = [record.bot_score for record in records]
    n = len(scores)
    mean = sum(scores) / n if n else 0.0
    wins = sum(score == 1.0 for score in scores)
    draws = sum(score == 0.5 for score in scores)
    losses = sum(score == 0.0 for score in scores)
    if n > 1:
        variance = sum((score - mean) ** 2 for score in scores) / (n - 1)
        margin = 1.96 * math.sqrt(variance / n)
    else:
        margin = 0.0
    low, high = max(0.0, mean - margin), min(1.0, mean + margin)

    def elo(score: float) -> float:
        score = min(0.999, max(0.001, score))
        return 400.0 * math.log10(score / (1.0 - score))

    return {
        "games": n,
        "wins": wins,
        "draws": draws,
        "losses": losses,
        "score": round(mean, 4),
        "score_95_percent": [round(low, 4), round(high, 4)],
        "estimated_elo_difference": round(elo(mean), 1),
        "elo_95_percent": [round(elo(low), 1), round(elo(high), 1)],
        "forfeits": sum(record.error is not None for record in records),
        "total_seconds": round(sum(record.duration_seconds for record in records), 3),
    }


def parse_integer_list(text: str) -> list[int]:
    values = [int(item.strip()) for item in text.split(",") if item.strip()]
    if not values:
        raise argparse.ArgumentTypeError("expected at least one integer")
    return values


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bot", type=Path, default=DEFAULT_BOT)
    parser.add_argument("--stockfish", type=Path, default=DEFAULT_STOCKFISH)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--skills", type=parse_integer_list, default=[0, 4, 8, 12, 16, 20])
    mode.add_argument("--elos", type=parse_integer_list)
    mode.add_argument("--generic-opponent", action="store_true")
    parser.add_argument("--opponent-name", default="Stockfish 17.1")
    parser.add_argument("--games-per-level", type=int, default=4)
    parser.add_argument("--movetime-ms", type=int, default=100)
    parser.add_argument("--max-plies", type=int, default=220)
    parser.add_argument("--hash-mb", type=int, default=64)
    parser.add_argument("--opening-offset", type=int, default=0)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()

    bot_path = args.bot.resolve()
    stockfish_path = args.stockfish.resolve()
    for path in (bot_path, stockfish_path):
        if not path.is_file():
            parser.error(f"engine not found: {path}")
    if args.games_per_level <= 0 or args.games_per_level % 2:
        parser.error("--games-per-level must be a positive even number")
    if args.movetime_ms < 10:
        parser.error("--movetime-ms must be at least 10")

    output = args.output or ROOT / "results" / datetime.now().strftime("%Y%m%d-%H%M%S")
    output.mkdir(parents=True, exist_ok=False)
    if args.generic_opponent:
        levels: list[tuple[int | None, int | None]] = [(None, None)]
    elif args.elos:
        levels = [(None, elo) for elo in args.elos]
    else:
        levels = [(skill, None) for skill in args.skills]

    manifest: dict[str, Any] = {
        "created_utc": datetime.now(timezone.utc).isoformat(),
        "platform": platform.platform(),
        "python": sys.version,
        "cpu_count": os.cpu_count(),
        "git_revision": git_revision(),
        "bot": {"path": str(bot_path), "sha256": sha256(bot_path)},
        "stockfish": {"path": str(stockfish_path), "sha256": sha256(stockfish_path)},
        "settings": {
            "levels": levels,
            "games_per_level": args.games_per_level,
            "movetime_ms": args.movetime_ms,
            "max_plies": args.max_plies,
            "hash_mb": args.hash_mb,
            "opening_offset": args.opening_offset,
            "workers": 1,
        },
    }
    (output / "manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")

    bot = UciEngine(bot_path)
    stockfish = UciEngine(stockfish_path)
    bot.configure({"Hash": args.hash_mb})
    stockfish.configure({"Threads": 1, "Hash": args.hash_mb, "Ponder": False})

    all_records: list[GameRecord] = []
    pgn_path = output / "games.pgn"
    try:
        with pgn_path.open("w", encoding="utf-8", newline="\n") as pgn_stream:
            game_number = 0
            for level, target_elo in levels:
                if level is not None:
                    if not 0 <= level <= 20:
                        raise ValueError(f"Stockfish skill outside 0..20: {level}")
                    stockfish.configure({"UCI_LimitStrength": False, "Skill Level": level})
                    label = f"skill {level}"
                elif target_elo is not None:
                    if not 1320 <= target_elo <= 3190:
                        raise ValueError(f"Stockfish Elo outside 1320..3190: {target_elo}")
                    stockfish.configure({"UCI_LimitStrength": True, "UCI_Elo": target_elo})
                    label = f"Elo {target_elo}"
                else:
                    label = args.opponent_name

                level_records: list[GameRecord] = []
                pairs = args.games_per_level // 2
                for pair in range(pairs):
                    opening_name, opening_moves = OPENINGS[
                        (args.opening_offset + pair) % len(OPENINGS)
                    ]
                    for bot_color in (chess.WHITE, chess.BLACK):
                        game_number += 1
                        bot.clear_hash()
                        stockfish.clear_hash()
                        record, game = play_game(
                            bot,
                            stockfish,
                            opening_name=opening_name,
                            opening_moves=opening_moves,
                            bot_color=bot_color,
                            move_time_ms=args.movetime_ms,
                            max_plies=args.max_plies,
                            level=level,
                            elo=target_elo,
                            game_number=game_number,
                            opponent_name=args.opponent_name,
                        )
                        level_records.append(record)
                        all_records.append(record)
                        print(game, file=pgn_stream, end="\n\n")
                        pgn_stream.flush()
                        print(
                            f"{label} game {len(level_records)}/{args.games_per_level}: "
                            f"bot {record.bot_color}, {record.result}, {record.termination}, "
                            f"{record.plies} plies, {record.duration_seconds:.1f}s",
                            flush=True,
                        )
                summary = summarize(level_records)
                print(
                    f"{label}: {summary['wins']}-{summary['draws']}-{summary['losses']} "
                    f"score {summary['score']:.1%}",
                    flush=True,
                )
    finally:
        bot.close()
        stockfish.close()

    raw = []
    for record in all_records:
        item = asdict(record)
        item["moves"] = [asdict(move) for move in record.moves]
        raw.append(item)
    (output / "games.json").write_text(json.dumps(raw, indent=2), encoding="utf-8")

    summaries: dict[str, Any] = {}
    for level, target_elo in levels:
        key = (f"skill_{level}" if level is not None else
               (f"elo_{target_elo}" if target_elo is not None else "generic"))
        subset = [r for r in all_records if r.level == level and r.elo == target_elo]
        summaries[key] = summarize(subset)
    (output / "summary.json").write_text(json.dumps(summaries, indent=2), encoding="utf-8")

    with (output / "games.csv").open("w", encoding="utf-8", newline="") as stream:
        fields = [name for name in GameRecord.__dataclass_fields__ if name != "moves"]
        writer = csv.DictWriter(stream, fieldnames=fields)
        writer.writeheader()
        for record in all_records:
            writer.writerow({name: getattr(record, name) for name in fields})

    print(f"Results written to {output}")
    return 0 if not any(record.error for record in all_records) else 2


if __name__ == "__main__":
    raise SystemExit(main())
