#!/usr/bin/env python3
"""Read-only structural and metadata inspection for a Maix APP ZIP."""

from __future__ import annotations

import argparse
import configparser
import hashlib
import json
import re
import stat
import sys
import zipfile
from collections import Counter
from pathlib import Path, PurePosixPath
from typing import Any, Dict, Iterable, List, Optional, Sequence, Set, Tuple

try:
    import yaml
except ImportError:  # Reported cleanly by main.
    yaml = None


APP_ID_RE = re.compile(r"^[a-z][a-z0-9_]{1,63}$")
VERSION_RE = re.compile(r"^\d+\.\d+\.\d+(?:[-+][0-9A-Za-z.-]+)?$")
SUSPICIOUS_PARTS = {".git", ".svn", "__pycache__", ".pytest_cache", ".mypy_cache"}
SUSPICIOUS_NAMES = {".env", "id_rsa", "id_ed25519", "desktop.ini", "thumbs.db", ".ds_store"}
SUSPICIOUS_SUFFIXES = {".pyc", ".pyo", ".log", ".core", ".tmp", ".bak", ".onnx", ".pt", ".pth"}
ELF_MACHINES = {
    3: "x86",
    40: "ARM",
    62: "x86-64",
    183: "AArch64",
    243: "RISC-V",
}


def _safe_member_name(name: str) -> Tuple[bool, str]:
    if "\x00" in name:
        return False, "contains NUL"
    if "\\" in name:
        return False, "uses backslashes"
    path = PurePosixPath(name)
    if path.is_absolute() or name.startswith("/"):
        return False, "is absolute"
    if any(part == ".." for part in path.parts):
        return False, "contains parent traversal"
    if path.parts and re.match(r"^[A-Za-z]:$", path.parts[0]):
        return False, "contains a drive prefix"
    return True, ""


def _sha256_stream(handle: Any) -> str:
    digest = hashlib.sha256()
    for chunk in iter(lambda: handle.read(1024 * 1024), b""):
        digest.update(chunk)
    return digest.hexdigest()


def _mode(info: zipfile.ZipInfo) -> int:
    return (info.external_attr >> 16) & 0xFFFF


def _elf_info(data: bytes) -> Optional[Dict[str, Any]]:
    if len(data) < 20 or data[:4] != b"\x7fELF":
        return None
    elf_class = {1: "ELF32", 2: "ELF64"}.get(data[4], f"unknown({data[4]})")
    endian = "little" if data[5] == 1 else "big" if data[5] == 2 else "unknown"
    if endian == "unknown":
        return {"class": elf_class, "endian": endian, "machine": "unknown"}
    machine_code = int.from_bytes(data[18:20], endian)
    return {
        "class": elf_class,
        "endian": endian,
        "machine_code": machine_code,
        "machine": ELF_MACHINES.get(machine_code, "unknown"),
    }


def _join(base: PurePosixPath, child: str) -> str:
    return (base / PurePosixPath(child)).as_posix()


def _load_yaml(archive: zipfile.ZipFile, member: str) -> Tuple[Optional[Dict[str, Any]], Optional[str]]:
    try:
        raw = archive.read(member)
        if len(raw) > 1024 * 1024:
            return None, "app.yaml exceeds 1 MiB"
        parsed = yaml.safe_load(raw.decode("utf-8-sig"))
    except Exception as exc:
        return None, f"{type(exc).__name__}: {exc}"
    if not isinstance(parsed, dict):
        return None, "app.yaml root must be a mapping"
    return parsed, None


def _metadata_checks(
    metadata: Dict[str, Any],
    app_member: str,
    members: Set[str],
    errors: List[str],
    warnings: List[str],
) -> Dict[str, Any]:
    base = PurePosixPath(app_member).parent
    app_id = metadata.get("id")
    version = metadata.get("version")
    if not isinstance(app_id, str) or not APP_ID_RE.fullmatch(app_id):
        errors.append("app.yaml id must match [a-z][a-z0-9_]{1,63}")
    if not isinstance(version, str) or not VERSION_RE.fullmatch(version):
        errors.append("app.yaml version must be semantic major.minor.patch")
    for key in ("name", "author", "desc"):
        if key in metadata and not isinstance(metadata[key], str):
            errors.append(f"app.yaml {key} must be a string")

    files = metadata.get("files")
    exclude = metadata.get("exclude")
    if files is not None and not isinstance(files, (list, dict)):
        errors.append("app.yaml files must be a list or mapping")
    if exclude is not None and not isinstance(exclude, list):
        errors.append("app.yaml exclude must be a list")
    if files is None:
        warnings.append("app.yaml has no files whitelist; review package contents carefully")

    icon = metadata.get("icon")
    if isinstance(icon, str) and icon:
        icon_member = _join(base, icon)
        if icon_member not in members:
            warnings.append(f"declared icon is missing: {icon}")

    entry_candidates: List[Tuple[str, str]] = [
        ("main.sh", _join(base, "main.sh")),
        ("main.py", _join(base, "main.py")),
    ]
    if isinstance(app_id, str):
        entry_candidates.append((app_id, _join(base, app_id)))
    present = [(label, member) for label, member in entry_candidates if member in members]
    if not present:
        errors.append("no official entry point found (main.sh, main.py, or app-id executable)")
    elif len(present) > 1:
        warnings.append(
            "multiple entry points exist; launcher precedence selects " + present[0][0]
        )

    return {
        "id": app_id if isinstance(app_id, str) else None,
        "version": version if isinstance(version, str) else None,
        "base": "" if str(base) == "." else base.as_posix(),
        "entry_points": [label for label, _ in present],
        "selected_entry": present[0][0] if present else None,
    }


def _mud_model_references(data: bytes) -> List[str]:
    text = data.decode("utf-8-sig")
    parser = configparser.ConfigParser(interpolation=None)
    parser.optionxform = str
    if not re.search(r"^\s*\[", text, flags=re.MULTILINE):
        text = "[mud]\n" + text
    parser.read_string(text)
    refs: List[str] = []
    for section in parser.sections():
        for key, value in parser.items(section):
            if key.lower() in {"model", "model_npu", "model_vnpu"} and value.strip():
                refs.append(value.strip().strip('"\''))
    return refs


def inspect(path: Path, max_uncompressed_mb: int) -> Dict[str, Any]:
    errors: List[str] = []
    warnings: List[str] = []
    file_records: List[Dict[str, Any]] = []
    model_checks: List[Dict[str, Any]] = []

    with zipfile.ZipFile(path, "r") as archive:
        infos = archive.infolist()
        names = [info.filename for info in infos]
        duplicates = [name for name, count in Counter(names).items() if count > 1]
        if duplicates:
            errors.append("duplicate ZIP members: " + ", ".join(sorted(duplicates)))

        max_bytes = max_uncompressed_mb * 1024 * 1024
        total_size = sum(info.file_size for info in infos)
        if total_size > max_bytes:
            errors.append(
                f"uncompressed size {total_size} exceeds inspection limit {max_bytes} bytes"
            )

        safe_names: Set[str] = set()
        for info in infos:
            safe, reason = _safe_member_name(info.filename)
            if not safe:
                errors.append(f"unsafe ZIP member {info.filename!r}: {reason}")
                continue
            if not info.is_dir():
                safe_names.add(PurePosixPath(info.filename).as_posix())
            if info.compress_size and info.file_size / info.compress_size > 1000:
                warnings.append(f"extreme compression ratio: {info.filename}")

        app_members = [name for name in safe_names if PurePosixPath(name).name == "app.yaml"]
        if len(app_members) != 1:
            errors.append(f"expected exactly one app.yaml, found {len(app_members)}")
            metadata = None
            metadata_summary: Dict[str, Any] = {}
        else:
            metadata, yaml_error = _load_yaml(archive, app_members[0])
            if yaml_error:
                errors.append("failed to parse app.yaml: " + yaml_error)
                metadata_summary = {}
            else:
                metadata_summary = _metadata_checks(
                    metadata or {}, app_members[0], safe_names, errors, warnings
                )

        if total_size <= max_bytes:
            for info in infos:
                if info.is_dir() or info.filename not in safe_names:
                    continue
                pure = PurePosixPath(info.filename)
                lower_name = pure.name.lower()
                lower_suffix = pure.suffix.lower()
                if any(part.lower() in SUSPICIOUS_PARTS for part in pure.parts):
                    warnings.append(f"development metadata included: {info.filename}")
                if lower_name in SUSPICIOUS_NAMES or lower_suffix in SUSPICIOUS_SUFFIXES:
                    warnings.append(f"review potentially unintended file: {info.filename}")
                mode = _mode(info)
                with archive.open(info, "r") as handle:
                    digest = _sha256_stream(handle)
                with archive.open(info, "r") as handle:
                    head = handle.read(64)
                record: Dict[str, Any] = {
                    "path": info.filename,
                    "size": info.file_size,
                    "sha256": digest,
                    "mode": oct(stat.S_IMODE(mode)) if mode else None,
                }
                elf = _elf_info(head)
                if elf:
                    record["elf"] = elf
                    if elf.get("machine") in {"x86", "x86-64"}:
                        warnings.append(f"desktop ELF architecture in app package: {info.filename}")
                file_records.append(record)

                if pure.suffix.lower() == ".mud" and info.file_size <= 1024 * 1024:
                    try:
                        refs = _mud_model_references(archive.read(info))
                    except Exception as exc:
                        warnings.append(
                            f"could not parse model references in {info.filename}: {type(exc).__name__}"
                        )
                        continue
                    for ref in refs:
                        safe_ref, reason = _safe_member_name(ref)
                        expected = _join(pure.parent, ref) if safe_ref else ref
                        exists = safe_ref and expected in safe_names
                        model_checks.append(
                            {"mud": info.filename, "reference": ref, "resolved": expected, "exists": exists}
                        )
                        if not safe_ref:
                            errors.append(f"unsafe model reference in {info.filename}: {reason}")
                        elif not exists:
                            errors.append(f"missing model referenced by {info.filename}: {ref}")

    return {
        "schema_version": 1,
        "input_name": path.name,
        "valid": not errors,
        "errors": errors,
        "warnings": sorted(set(warnings)),
        "metadata": metadata_summary,
        "archive": {
            "member_count": len(file_records),
            "uncompressed_bytes": sum(record["size"] for record in file_records),
        },
        "model_references": model_checks,
        "files": file_records,
    }


def _parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Inspect a MaixCAM Pro APP ZIP without extracting it.")
    parser.add_argument("package", type=Path)
    parser.add_argument("--json", type=Path, help="Write the report to this explicit path.")
    parser.add_argument("--max-uncompressed-mb", type=int, default=512)
    parser.add_argument("--warnings-as-errors", action="store_true")
    return parser.parse_args()


def main() -> int:
    args = _parse_args()
    if yaml is None:
        print("PyYAML is required. Install dependencies from requirements.txt.", file=sys.stderr)
        return 2
    if not args.package.is_file():
        print(f"Package is not a file: {args.package}", file=sys.stderr)
        return 2
    if args.max_uncompressed_mb <= 0:
        print("--max-uncompressed-mb must be positive", file=sys.stderr)
        return 2
    try:
        report = inspect(args.package, args.max_uncompressed_mb)
    except (OSError, zipfile.BadZipFile, UnicodeError) as exc:
        print(f"Failed to inspect package: {type(exc).__name__}: {exc}", file=sys.stderr)
        return 2

    text = json.dumps(report, ensure_ascii=False, indent=2, sort_keys=True) + "\n"
    if args.json:
        args.json.write_text(text, encoding="utf-8")
        print(f"Wrote package inspection: {args.json.name}")
    else:
        sys.stdout.write(text)
    if not report["valid"]:
        return 1
    if args.warnings_as_errors and report["warnings"]:
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
