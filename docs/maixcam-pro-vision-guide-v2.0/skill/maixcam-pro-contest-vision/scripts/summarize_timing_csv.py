#!/usr/bin/env python3
"""Validate and summarize MaixCAM Pro timing CSV logs without modifying them."""

from __future__ import annotations

import argparse
import csv
import json
import math
import statistics
import sys
from collections import Counter
from pathlib import Path
from typing import Any, Dict, Iterable, List, Optional, Sequence, Tuple


TRUE_VALUES = {"1", "true", "yes", "y", "detected", "measured"}
FALSE_VALUES = {"0", "false", "no", "n", "miss", "lost"}


def _number(value: str) -> Optional[float]:
    value = value.strip()
    if not value:
        return None
    try:
        result = float(value)
    except ValueError:
        return None
    return result if math.isfinite(result) else None


def _percentile(sorted_values: Sequence[float], percentile: float) -> Optional[float]:
    if not sorted_values:
        return None
    if len(sorted_values) == 1:
        return sorted_values[0]
    rank = (len(sorted_values) - 1) * percentile
    lower = math.floor(rank)
    upper = math.ceil(rank)
    if lower == upper:
        return sorted_values[lower]
    weight = rank - lower
    return sorted_values[lower] * (1.0 - weight) + sorted_values[upper] * weight


def _stats(values: Iterable[float]) -> Dict[str, float]:
    ordered = sorted(values)
    return {
        "count": len(ordered),
        "mean": round(statistics.fmean(ordered), 6),
        "p50": round(_percentile(ordered, 0.50) or 0.0, 6),
        "p95": round(_percentile(ordered, 0.95) or 0.0, 6),
        "p99": round(_percentile(ordered, 0.99) or 0.0, 6),
        "max": round(max(ordered), 6),
        "min": round(min(ordered), 6),
    }


def _bool(value: str) -> Optional[bool]:
    normalized = value.strip().lower()
    if normalized in TRUE_VALUES:
        return True
    if normalized in FALSE_VALUES:
        return False
    return None


def _load(path: Path) -> Tuple[List[Dict[str, str]], List[str]]:
    errors: List[str] = []
    with path.open("r", encoding="utf-8-sig", newline="") as handle:
        reader = csv.DictReader(handle)
        if not reader.fieldnames:
            return [], ["CSV has no header"]
        normalized = [name.strip() if name else "" for name in reader.fieldnames]
        if any(not name for name in normalized):
            errors.append("CSV contains an empty header name")
        if len(set(normalized)) != len(normalized):
            errors.append("CSV contains duplicate header names")
        reader.fieldnames = normalized
        rows = []
        for row_number, row in enumerate(reader, start=2):
            clean = {(key or "").strip(): (value or "").strip() for key, value in row.items()}
            if not any(clean.values()):
                continue
            clean["__row_number"] = str(row_number)
            rows.append(clean)
    if not rows:
        errors.append("CSV has no data rows")
    return rows, errors


def _derive(rows: List[Dict[str, str]], errors: List[str]) -> None:
    for row in rows:
        row_number = row["__row_number"]
        if not row.get("total_ms"):
            start = _number(row.get("loop_start_ms", ""))
            end = _number(row.get("loop_end_ms", ""))
            if start is not None and end is not None:
                row["total_ms"] = str(end - start)
        if not row.get("frame_age_ms"):
            capture = _number(row.get("capture_ts_ms", ""))
            control = _number(row.get("control_ts_ms", ""))
            if capture is not None and control is not None:
                row["frame_age_ms"] = str(control - capture)
        if not row.get("source_frame_lag"):
            frame_id = _number(row.get("frame_id", ""))
            source_id = _number(row.get("result_source_frame_id", ""))
            if frame_id is not None and source_id is not None:
                row["source_frame_lag"] = str(frame_id - source_id)
        for key, value in row.items():
            if key == "__row_number" or not value:
                continue
            if key.endswith("_ms") or key in {
                "frame_id",
                "result_source_frame_id",
                "source_frame_lag",
                "queue_depth",
                "dropped_frames",
            }:
                parsed = _number(value)
                if parsed is None:
                    errors.append(f"row {row_number}: {key} is not a finite number")
                elif key.endswith("_ms") and key not in {
                    "timestamp_ms",
                    "capture_ts_ms",
                    "control_ts_ms",
                    "loop_start_ms",
                    "loop_end_ms",
                } and parsed < 0:
                    errors.append(f"row {row_number}: {key} is negative")
        if "detected" in row and _bool(row["detected"]) is None:
            errors.append(f"row {row_number}: detected is not a recognized boolean")


def _numeric_columns(rows: List[Dict[str, str]]) -> Dict[str, List[float]]:
    values: Dict[str, List[float]] = {}
    headers = set().union(*(row.keys() for row in rows))
    for key in sorted(headers):
        if key.startswith("__"):
            continue
        if not (
            key.endswith("_ms")
            or key
            in {
                "source_frame_lag",
                "queue_depth",
                "dropped_frames",
            }
        ):
            continue
        parsed = [_number(row.get(key, "")) for row in rows]
        valid = [value for value in parsed if value is not None]
        if valid:
            values[key] = valid
    return values


def _miss_summary(rows: List[Dict[str, str]]) -> Dict[str, Any]:
    if not any("detected" in row for row in rows):
        return {"available": False}

    best_frames = 0
    best_span_ms = 0.0
    current: List[Dict[str, str]] = []
    measured = 0
    missed = 0

    def finish_run(run: List[Dict[str, str]]) -> Tuple[int, float]:
        if not run:
            return 0, 0.0
        timestamps = [_number(row.get("timestamp_ms", "")) for row in run]
        valid_ts = [value for value in timestamps if value is not None]
        if len(valid_ts) >= 2:
            span = max(valid_ts) - min(valid_ts)
        else:
            span = sum(_number(row.get("total_ms", "")) or 0.0 for row in run)
        return len(run), span

    for row in rows:
        value = _bool(row.get("detected", ""))
        if value is True:
            measured += 1
            frames, span = finish_run(current)
            if frames > best_frames or (frames == best_frames and span > best_span_ms):
                best_frames, best_span_ms = frames, span
            current = []
        elif value is False:
            missed += 1
            current.append(row)
    frames, span = finish_run(current)
    if frames > best_frames or (frames == best_frames and span > best_span_ms):
        best_frames, best_span_ms = frames, span

    return {
        "available": True,
        "measured_rows": measured,
        "miss_rows": missed,
        "measurement_rate": round(measured / max(1, measured + missed), 6),
        "longest_miss_run_frames": best_frames,
        "longest_miss_run_span_ms": round(best_span_ms, 6),
    }


def _throughput(rows: List[Dict[str, str]], columns: Dict[str, List[float]]) -> Dict[str, Any]:
    result: Dict[str, Any] = {}
    timestamps = [_number(row.get("timestamp_ms", "")) for row in rows]
    valid_ts = [value for value in timestamps if value is not None]
    if len(valid_ts) >= 2:
        span_ms = max(valid_ts) - min(valid_ts)
        if span_ms > 0:
            result["observed_rows_per_second"] = round((len(valid_ts) - 1) * 1000.0 / span_ms, 6)
            result["timestamp_span_ms"] = round(span_ms, 6)
    if "total_ms" in columns and statistics.fmean(columns["total_ms"]) > 0:
        result["mean_loop_capacity_fps"] = round(1000.0 / statistics.fmean(columns["total_ms"]), 6)
        result["note"] = "Loop capacity is derived from mean total_ms; it is not camera or vision FPS."
    return result


def summarize(path: Path) -> Dict[str, Any]:
    rows, errors = _load(path)
    if rows:
        _derive(rows, errors)
    columns = _numeric_columns(rows) if rows else {}
    state_counts = Counter(
        row.get("result_state", "").strip().upper()
        for row in rows
        if row.get("result_state", "").strip()
    )
    report: Dict[str, Any] = {
        "schema_version": 1,
        "input_name": path.name,
        "row_count": len(rows),
        "validation_errors": errors,
        "metrics": {name: _stats(values) for name, values in columns.items()},
        "throughput": _throughput(rows, columns),
        "detection": _miss_summary(rows),
        "state_counts": dict(sorted(state_counts.items())),
    }
    return report


def _parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Validate and summarize a structured timing CSV.")
    parser.add_argument("input", type=Path)
    parser.add_argument("--json", type=Path, help="Write summary JSON to this explicit path.")
    parser.add_argument("--strict", action="store_true", help="Return non-zero when any validation error exists.")
    return parser.parse_args()


def main() -> int:
    args = _parse_args()
    if not args.input.is_file():
        print(f"Input is not a file: {args.input}", file=sys.stderr)
        return 2
    try:
        report = summarize(args.input)
    except (OSError, UnicodeError, csv.Error) as exc:
        print(f"Failed to read CSV: {type(exc).__name__}: {exc}", file=sys.stderr)
        return 2

    text = json.dumps(report, ensure_ascii=False, indent=2, sort_keys=True) + "\n"
    if args.json:
        args.json.write_text(text, encoding="utf-8")
        print(f"Wrote timing summary: {args.json.name}")
    else:
        sys.stdout.write(text)
    return 1 if args.strict and report["validation_errors"] else 0


if __name__ == "__main__":
    raise SystemExit(main())
