"""Combine benchmark shard JSON files into one report."""

from __future__ import annotations

import argparse
import json
import math
from collections import defaultdict
from pathlib import Path
from typing import Any


def summarize(records: list[dict[str, Any]]) -> dict[str, Any]:
    scores = [float(record["bot_score"]) for record in records]
    count = len(scores)
    mean = sum(scores) / count if count else 0.0
    if count > 1:
        variance = sum((score - mean) ** 2 for score in scores) / (count - 1)
        margin = 1.96 * math.sqrt(variance / count)
    else:
        margin = 0.0
    low, high = max(0.0, mean - margin), min(1.0, mean + margin)

    candidate_moves = [
        move for record in records for move in record.get("moves", [])
        if move.get("side") == record.get("bot_color")
    ]
    opponent_moves = [
        move for record in records for move in record.get("moves", [])
        if move.get("side") != record.get("bot_color")
    ]

    def average(moves: list[dict[str, Any]], field: str) -> float | None:
        values = [float(move[field]) for move in moves if move.get(field) is not None]
        return round(sum(values) / len(values), 1) if values else None

    def elo(score: float) -> float:
        score = min(0.999, max(0.001, score))
        return 400.0 * math.log10(score / (1.0 - score))

    return {
        "games": count,
        "wins": sum(score == 1.0 for score in scores),
        "draws": sum(score == 0.5 for score in scores),
        "losses": sum(score == 0.0 for score in scores),
        "score": round(mean, 4),
        "score_95_percent": [round(low, 4), round(high, 4)],
        "estimated_elo_difference": round(elo(mean), 1),
        "elo_95_percent": [round(elo(low), 1), round(elo(high), 1)],
        "forfeits": sum(record.get("error") is not None for record in records),
        "total_seconds": round(sum(float(record["duration_seconds"]) for record in records), 3),
        "candidate_average_depth": average(candidate_moves, "depth"),
        "opponent_average_depth": average(opponent_moves, "depth"),
        "candidate_average_nodes": average(candidate_moves, "nodes"),
        "opponent_average_nodes": average(opponent_moves, "nodes"),
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("input", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()

    files = sorted(args.input.rglob("games.json"))
    if not files:
        raise SystemExit(f"No games.json files beneath {args.input}")
    records: list[dict[str, Any]] = []
    for path in files:
        data = json.loads(path.read_text(encoding="utf-8"))
        if not isinstance(data, list):
            raise SystemExit(f"Expected a list in {path}")
        records.extend(data)

    groups: dict[str, list[dict[str, Any]]] = defaultdict(list)
    for record in records:
        if record.get("level") is not None:
            key = f"skill_{record['level']}"
        elif record.get("elo") is not None:
            key = f"elo_{record['elo']}"
        else:
            key = "generic"
        groups[key].append(record)

    combined = {key: summarize(group) for key, group in sorted(groups.items())}
    args.output.mkdir(parents=True, exist_ok=True)
    (args.output / "games.json").write_text(json.dumps(records, indent=2), encoding="utf-8")
    (args.output / "summary.json").write_text(json.dumps(combined, indent=2), encoding="utf-8")

    lines = [
        "# Ironleaf cloud benchmark",
        "",
        "| Opponent | Games | W-D-L | Score | Estimated Elo gap | 95% Elo interval | Forfeits |",
        "|---|---:|---:|---:|---:|---:|---:|",
    ]
    for key, summary in combined.items():
        label = key.replace("skill_", "Skill ").replace("elo_", "Elo ")
        if label == "generic":
            label = "Candidate vs baseline"
        wdl = f"{summary['wins']}-{summary['draws']}-{summary['losses']}"
        interval = f"{summary['elo_95_percent'][0]:+.0f} to {summary['elo_95_percent'][1]:+.0f}"
        lines.append(
            f"| {label} | {summary['games']} | {wdl} | {summary['score']:.1%} | "
            f"{summary['estimated_elo_difference']:+.0f} | {interval} | {summary['forfeits']} |"
        )
    report = "\n".join(lines) + "\n"
    report += "\n## Search effort\n\n"
    report += "| Opponent | Candidate depth | Opponent depth | Candidate nodes/move | Opponent nodes/move |\n"
    report += "|---|---:|---:|---:|---:|\n"
    for key, summary in combined.items():
        label = key.replace("skill_", "Skill ").replace("elo_", "Elo ")
        if label == "generic":
            label = "Candidate vs baseline"
        report += (
            f"| {label} | {summary['candidate_average_depth']} | {summary['opponent_average_depth']} | "
            f"{summary['candidate_average_nodes']} | {summary['opponent_average_nodes']} |\n"
        )
    (args.output / "report.md").write_text(report, encoding="utf-8")
    print(report)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
