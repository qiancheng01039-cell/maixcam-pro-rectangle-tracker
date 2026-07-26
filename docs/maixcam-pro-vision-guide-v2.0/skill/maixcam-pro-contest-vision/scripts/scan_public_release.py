#!/usr/bin/env python3
"""Read-only privacy and secret scanner for public release trees and ZIP files."""

from __future__ import annotations

import argparse
import json
import re
import sys
import zipfile
from collections import Counter
from dataclasses import asdict, dataclass
from pathlib import Path
from typing import Any, Dict, Iterable, Iterator, List, Optional, Pattern, Sequence, Tuple


TEXT_SUFFIXES = {
    "",
    ".c",
    ".cc",
    ".cfg",
    ".cmake",
    ".conf",
    ".cpp",
    ".csv",
    ".h",
    ".hpp",
    ".html",
    ".ini",
    ".json",
    ".md",
    ".mud",
    ".py",
    ".sh",
    ".toml",
    ".tsv",
    ".txt",
    ".xml",
    ".yaml",
    ".yml",
}

SEVERITY_RANK = {"none": 99, "high": 3, "medium": 2, "low": 1}


@dataclass(frozen=True)
class Rule:
    name: str
    severity: str
    pattern: Pattern[str]
    description: str


@dataclass
class Finding:
    rule: str
    severity: str
    path: str
    line: int
    excerpt: str


RULES: Sequence[Rule] = (
    Rule(
        "private_key",
        "high",
        re.compile(r"-----BEGIN (?:RSA |EC |OPENSSH |DSA )?PRIVATE KEY-----"),
        "private-key material",
    ),
    Rule(
        "openai_style_token",
        "high",
        re.compile(r"\bsk-[A-Za-z0-9_-]{20,}\b"),
        "API token beginning with sk-",
    ),
    Rule(
        "github_token",
        "high",
        re.compile(r"\b(?:ghp|gho|ghu|ghs|github_pat)_[A-Za-z0-9_]{20,}\b"),
        "GitHub access token",
    ),
    Rule(
        "aws_access_key",
        "high",
        re.compile(r"\b(?:AKIA|ASIA)[A-Z0-9]{16}\b"),
        "AWS access key ID",
    ),
    Rule(
        "password_assignment",
        "high",
        re.compile(
            r"(?i)\b(?:password|passwd|pwd|wifi_password|wifi_pass)\s*[:=]\s*[\"']?[^\s\"'<>]{4,}"
        ),
        "password-like assignment",
    ),
    Rule(
        "windows_user_home",
        "medium",
        re.compile(r"(?i)\b[A-Z]:\\Users\\(?!<)[^\\\s\"'<>]+(?:\\[^\s\"'<>]*)?"),
        "Windows user-home path",
    ),
    Rule(
        "windows_absolute_path",
        "medium",
        re.compile(r"(?i)(?<![A-Za-z0-9_])[A-Z]:\\(?!Users\\<)[^\s\"'<>]+"),
        "absolute Windows path",
    ),
    Rule(
        "unix_user_home",
        "medium",
        re.compile(r"/(?:home|Users)/(?!<)[^/\s\"'<>]+(?:/[^\s\"'<>]*)?"),
        "Unix or macOS user-home path",
    ),
    Rule(
        "codex_state_path",
        "medium",
        re.compile(r"(?i)(?:[\\/])\.codex(?:[\\/])(?:sessions|threads|state|history)[^\s\"']*"),
        "private Codex state path",
    ),
    Rule(
        "conversation_identifier",
        "medium",
        re.compile(
            r"(?i)\b(?:thread|task|conversation|rollout)[-_ ]?id\s*[:=]\s*[\"']?[0-9a-f-]{16,}"
        ),
        "conversation or task identifier",
    ),
    Rule(
        "mac_address",
        "medium",
        re.compile(r"\b(?:[0-9A-Fa-f]{2}[:-]){5}[0-9A-Fa-f]{2}\b"),
        "MAC address",
    ),
    Rule(
        "email_address",
        "low",
        re.compile(r"\b[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}\b"),
        "email address",
    ),
    Rule(
        "ipv4_address",
        "low",
        re.compile(r"(?<!\d)(?:25[0-5]|2[0-4]\d|1?\d?\d)(?:\.(?:25[0-5]|2[0-4]\d|1?\d?\d)){3}(?!\d)"),
        "IPv4 address",
    ),
    Rule(
        "device_identifier_assignment",
        "low",
        re.compile(
            r"(?i)\b(?:serial(?:_number)?|device_id|hostname|ssid|username|student_id)\s*[:=]\s*[\"']?[^\s\"'<>]{3,}"
        ),
        "device, network, or personal identifier assignment",
    ),
)


def _is_text_name(name: str) -> bool:
    path = Path(name)
    return path.suffix.lower() in TEXT_SUFFIXES or path.name.lower() in {
        "license",
        "notice",
        "dockerfile",
        "makefile",
        "cmakelists.txt",
        "requirements.txt",
    }


def _decode(data: bytes) -> Optional[str]:
    if b"\x00" in data[:4096] and not data.startswith((b"\xff\xfe", b"\xfe\xff")):
        return None
    for encoding in ("utf-8-sig", "utf-16"):
        try:
            return data.decode(encoding)
        except UnicodeError:
            continue
    return None


def _redacted_excerpt(line: str) -> str:
    redacted = line
    for rule in RULES:
        redacted = rule.pattern.sub("<REDACTED>", redacted)
    redacted = redacted.strip().replace("\t", " ")
    return redacted[:200] + ("..." if len(redacted) > 200 else "")


def _scan_text(text: str, display_path: str) -> List[Finding]:
    findings: List[Finding] = []
    for line_number, line in enumerate(text.splitlines(), start=1):
        for rule in RULES:
            if rule.pattern.search(line):
                findings.append(
                    Finding(
                        rule=rule.name,
                        severity=rule.severity,
                        path=display_path,
                        line=line_number,
                        excerpt=_redacted_excerpt(line),
                    )
                )
    return findings


def _iter_tree(root: Path, excludes: Sequence[str]) -> Iterator[Tuple[Path, str]]:
    if root.is_file():
        yield root, root.name
        return
    for path in sorted(root.rglob("*")):
        if not path.is_file():
            continue
        relative = path.relative_to(root)
        if any(part in {".git", "__pycache__", ".pytest_cache"} for part in relative.parts):
            continue
        if any(relative.match(pattern) for pattern in excludes):
            continue
        yield path, relative.as_posix()


def _scan_zip(path: Path, display_path: str, max_bytes: int) -> Tuple[List[Finding], List[str], int]:
    findings: List[Finding] = []
    notes: List[str] = []
    scanned = 0
    try:
        with zipfile.ZipFile(path, "r") as archive:
            for info in archive.infolist():
                if info.is_dir() or not _is_text_name(info.filename):
                    continue
                if info.file_size > max_bytes:
                    notes.append(f"skipped oversized ZIP member: {display_path}!{info.filename}")
                    continue
                try:
                    data = archive.read(info)
                except (OSError, RuntimeError, zipfile.BadZipFile) as exc:
                    notes.append(
                        f"failed to read ZIP member {display_path}!{info.filename}: {type(exc).__name__}"
                    )
                    continue
                text = _decode(data)
                if text is None:
                    continue
                scanned += 1
                findings.extend(_scan_text(text, f"{display_path}!{info.filename}"))
    except zipfile.BadZipFile:
        notes.append(f"not a readable ZIP archive: {display_path}")
    return findings, notes, scanned


def scan(root: Path, max_bytes: int, excludes: Sequence[str]) -> Dict[str, Any]:
    findings: List[Finding] = []
    notes: List[str] = []
    scanned_files = 0
    skipped_files = 0
    scanner_path = Path(__file__).resolve()

    for path, display_path in _iter_tree(root, excludes):
        try:
            if path.resolve() == scanner_path:
                notes.append("skipped the running scanner source to avoid regex self-matches")
                continue
        except OSError:
            pass
        if path.suffix.lower() == ".zip":
            zip_findings, zip_notes, zip_count = _scan_zip(path, display_path, max_bytes)
            findings.extend(zip_findings)
            notes.extend(zip_notes)
            scanned_files += zip_count
            continue
        if not _is_text_name(path.name):
            skipped_files += 1
            continue
        try:
            size = path.stat().st_size
            if size > max_bytes:
                skipped_files += 1
                notes.append(f"skipped oversized text file: {display_path}")
                continue
            text = _decode(path.read_bytes())
        except OSError as exc:
            notes.append(f"failed to read {display_path}: {type(exc).__name__}")
            continue
        if text is None:
            skipped_files += 1
            continue
        scanned_files += 1
        findings.extend(_scan_text(text, display_path))

    findings.sort(key=lambda item: (-SEVERITY_RANK[item.severity], item.path, item.line, item.rule))
    severity_counts = Counter(item.severity for item in findings)
    rule_counts = Counter(item.rule for item in findings)
    return {
        "schema_version": 1,
        "root_name": root.resolve().name,
        "scanned_text_files": scanned_files,
        "skipped_files": skipped_files,
        "finding_count": len(findings),
        "severity_counts": dict(sorted(severity_counts.items())),
        "rule_counts": dict(sorted(rule_counts.items())),
        "findings": [asdict(item) for item in findings],
        "notes": notes,
        "disclaimer": "Heuristic scan only. Review findings and third-party licenses manually.",
    }


def _parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Scan a public release tree or text-bearing ZIP files without modifying them."
    )
    parser.add_argument("path", type=Path)
    parser.add_argument("--json", type=Path, help="Write the report to this explicit path.")
    parser.add_argument("--max-file-mb", type=int, default=8)
    parser.add_argument("--exclude", action="append", default=[], help="Relative pathlib glob; repeatable.")
    parser.add_argument(
        "--fail-on",
        choices=("high", "medium", "low", "none"),
        default="medium",
        help="Return 1 when a finding at or above this severity exists.",
    )
    return parser.parse_args()


def main() -> int:
    args = _parse_args()
    if not args.path.exists():
        print(f"Path does not exist: {args.path}", file=sys.stderr)
        return 2
    if args.max_file_mb <= 0:
        print("--max-file-mb must be positive", file=sys.stderr)
        return 2
    try:
        report = scan(args.path, args.max_file_mb * 1024 * 1024, args.exclude)
    except OSError as exc:
        print(f"Scan failed: {type(exc).__name__}: {exc}", file=sys.stderr)
        return 2

    text = json.dumps(report, ensure_ascii=False, indent=2, sort_keys=True) + "\n"
    if args.json:
        args.json.write_text(text, encoding="utf-8")
        print(f"Wrote public-release scan: {args.json.name}")
    else:
        sys.stdout.write(text)

    threshold = SEVERITY_RANK[args.fail_on]
    if args.fail_on != "none" and any(
        SEVERITY_RANK[finding["severity"]] >= threshold for finding in report["findings"]
    ):
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
