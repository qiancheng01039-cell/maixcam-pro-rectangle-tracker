#!/usr/bin/env python3
"""Validate a structured evidence CSV without modifying it."""

from __future__ import annotations

import argparse
import csv
import json
import re
import sys
from collections import Counter
from datetime import datetime
from pathlib import Path
from typing import Any, Dict, List, Sequence, Tuple


REQUIRED_COLUMNS = (
    "claim_id",
    "claim",
    "evidence_class",
    "source",
    "retrieved_at",
    "upstream_ref",
    "board",
    "conditions",
    "procedure",
    "status",
)

RECOMMENDED_COLUMNS = (
    "sensor_lens",
    "os_runtime",
    "sdk_toolchain",
    "artifact",
    "notes",
)

EVIDENCE_CLASSES = {"O", "S", "H", "B", "C", "E"}
STATUSES = {"proposed", "verified", "contradicted", "superseded"}
CLAIM_ID_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9_.:-]{1,63}$")
WINDOWS_ABSOLUTE_RE = re.compile(r"(?i)^[A-Z]:[\\/]")
USER_HOME_RE = re.compile(r"(?i)(?:[A-Z]:[\\/]Users[\\/][^\\/]+|/(?:home|Users)/[^/]+)")


def _parse_iso8601(value: str) -> bool:
    try:
        datetime.fromisoformat(value.strip().replace("Z", "+00:00"))
        return True
    except ValueError:
        return False


def _read_csv(path: Path) -> Tuple[List[str], List[Dict[str, str]], List[str]]:
    errors: List[str] = []
    with path.open("r", encoding="utf-8-sig", newline="") as handle:
        reader = csv.DictReader(handle)
        if not reader.fieldnames:
            return [], [], ["CSV has no header"]
        headers = [header.strip() if header else "" for header in reader.fieldnames]
        if any(not header for header in headers):
            errors.append("CSV contains an empty header name")
        duplicates = [name for name, count in Counter(headers).items() if count > 1]
        if duplicates:
            errors.append("CSV contains duplicate headers: " + ", ".join(sorted(duplicates)))
        reader.fieldnames = headers
        rows: List[Dict[str, str]] = []
        for row_number, row in enumerate(reader, start=2):
            clean = {(key or "").strip(): (value or "").strip() for key, value in row.items()}
            if not any(clean.values()):
                continue
            clean["__row"] = str(row_number)
            rows.append(clean)
    return headers, rows, errors


def _validate(headers: Sequence[str], rows: Sequence[Dict[str, str]]) -> Dict[str, Any]:
    errors: List[str] = []
    warnings: List[str] = []

    missing_headers = [name for name in REQUIRED_COLUMNS if name not in headers]
    if missing_headers:
        errors.append("missing required columns: " + ", ".join(missing_headers))
    missing_recommended = [name for name in RECOMMENDED_COLUMNS if name not in headers]
    if missing_recommended:
        warnings.append("missing recommended columns: " + ", ".join(missing_recommended))
    if not rows:
        errors.append("matrix has no evidence rows")

    seen_claim_ids: Counter[str] = Counter()
    class_counts: Counter[str] = Counter()
    status_counts: Counter[str] = Counter()

    for row in rows:
        row_number = row["__row"]
        claim_id = row.get("claim_id", "")
        label = claim_id or f"row {row_number}"
        for column in REQUIRED_COLUMNS:
            if column in headers and not row.get(column, ""):
                errors.append(f"{label}: required field {column} is empty")

        if claim_id:
            seen_claim_ids[claim_id] += 1
            if not CLAIM_ID_RE.fullmatch(claim_id):
                errors.append(f"{label}: claim_id must be 2-64 safe identifier characters")

        evidence_class = row.get("evidence_class", "").upper()
        if evidence_class:
            class_counts[evidence_class] += 1
            if evidence_class not in EVIDENCE_CLASSES:
                errors.append(f"{label}: unknown evidence_class {evidence_class!r}")

        status = row.get("status", "").lower()
        if status:
            status_counts[status] += 1
            if status not in STATUSES:
                errors.append(f"{label}: unknown status {status!r}")
        if evidence_class == "E" and status == "verified":
            errors.append(f"{label}: an engineering hypothesis cannot remain class E when verified")

        board = row.get("board", "")
        normalized_board = re.sub(r"[_\s]+", "-", board.strip().lower())
        if board and normalized_board != "maixcam-pro":
            errors.append(f"{label}: board must be MaixCAM-Pro for this Skill")
        if status in {"contradicted", "superseded"} and not row.get("notes", ""):
            warnings.append(f"{label}: {status} evidence should explain the conflict or replacement in notes")

        retrieved_at = row.get("retrieved_at", "")
        if retrieved_at and not _parse_iso8601(retrieved_at):
            errors.append(f"{label}: retrieved_at is not ISO 8601")

        source = row.get("source", "")
        if source:
            if WINDOWS_ABSOLUTE_RE.match(source) or source.startswith("/"):
                warnings.append(f"{label}: source is absolute; use a public URL or project-relative path")
            if USER_HOME_RE.search(source):
                errors.append(f"{label}: source contains a user-home path and is not public-safe")

        artifact = row.get("artifact", "")
        if evidence_class in {"B", "C"} and "artifact" in headers and not artifact:
            warnings.append(f"{label}: board/calibrated evidence should identify its raw artifact")
        if evidence_class == "O" and source and not (
            source.startswith("https://") or source.startswith("http://")
        ):
            warnings.append(f"{label}: official evidence should usually cite a public official URL")
        if evidence_class in {"B", "C"} and row.get("board", "").lower() in {"n/a", "none", "host"}:
            errors.append(f"{label}: board/calibrated evidence must identify the target board")

    for claim_id, count in sorted(seen_claim_ids.items()):
        if count > 1:
            errors.append(f"duplicate claim_id {claim_id!r} appears {count} times")

    return {
        "row_count": len(rows),
        "valid": not errors,
        "errors": errors,
        "warnings": warnings,
        "evidence_class_counts": dict(sorted(class_counts.items())),
        "status_counts": dict(sorted(status_counts.items())),
    }


def _parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Validate a MaixCAM Pro evidence/version CSV matrix.")
    parser.add_argument("matrix", type=Path)
    parser.add_argument("--json", type=Path, help="Write the validation report to this explicit path.")
    parser.add_argument("--warnings-as-errors", action="store_true")
    return parser.parse_args()


def main() -> int:
    args = _parse_args()
    if not args.matrix.is_file():
        print(f"Matrix is not a file: {args.matrix}", file=sys.stderr)
        return 2
    try:
        headers, rows, read_errors = _read_csv(args.matrix)
    except (OSError, UnicodeError, csv.Error) as exc:
        print(f"Failed to read matrix: {type(exc).__name__}: {exc}", file=sys.stderr)
        return 2

    report = _validate(headers, rows)
    report["schema_version"] = 1
    report["input_name"] = args.matrix.name
    if read_errors:
        report["errors"] = read_errors + report["errors"]
        report["valid"] = False

    text = json.dumps(report, ensure_ascii=False, indent=2, sort_keys=True) + "\n"
    if args.json:
        args.json.write_text(text, encoding="utf-8")
        print(f"Wrote evidence validation: {args.json.name}")
    else:
        sys.stdout.write(text)
    if not report["valid"]:
        return 1
    if args.warnings_as_errors and report["warnings"]:
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
