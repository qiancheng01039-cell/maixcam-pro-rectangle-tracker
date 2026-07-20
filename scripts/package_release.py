#!/usr/bin/env python3

from pathlib import Path
import copy
import hashlib
import os
import stat
import zipfile

from maixtool.app_release import pack
import yaml


def normalize_archive_modes(archive: Path) -> None:
    temporary = archive.with_suffix(archive.suffix + ".tmp")
    executable_suffix = "/rectangle_tracker_cpp"
    try:
        with zipfile.ZipFile(archive, "r") as source, zipfile.ZipFile(
            temporary, "w"
        ) as destination:
            destination.comment = source.comment
            for original in source.infolist():
                info = copy.copy(original)
                info.create_system = 3
                if info.is_dir():
                    mode = stat.S_IFDIR | 0o755
                    info.external_attr = (mode << 16) | 0x10
                else:
                    executable = (
                        info.filename.endswith(executable_suffix)
                        or "/dl_lib/" in info.filename
                    )
                    mode = stat.S_IFREG | (0o755 if executable else 0o644)
                    info.external_attr = mode << 16
                destination.writestr(info, source.read(original.filename))
        os.replace(temporary, archive)
    finally:
        if temporary.exists():
            temporary.unlink()


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def update_release_info(project_dir: Path, archive: Path) -> None:
    app_info = yaml.safe_load(
        (project_dir / "app.yaml").read_text(encoding="utf-8")
    )
    version = str(app_info["version"])
    release_info = project_dir / "dist" / f"release_info_v{version}.yaml"
    data = yaml.safe_load(release_info.read_text(encoding="utf-8"))
    data["filename"] = archive.name
    data["filesize"] = archive.stat().st_size
    data["path"] = str(archive.resolve())
    data["sha256sum"] = sha256(archive)
    release_info.write_text(
        yaml.safe_dump(data, allow_unicode=True, sort_keys=False),
        encoding="utf-8",
    )
    verified = yaml.safe_load(release_info.read_text(encoding="utf-8"))
    if (
        verified.get("sha256sum") != sha256(archive)
        or int(verified.get("filesize", -1)) != archive.stat().st_size
    ):
        raise RuntimeError("release_info verification failed")


def main() -> None:
    project_dir = Path(__file__).resolve().parent.parent
    executable = project_dir / "build" / "rectangle_tracker_cpp"
    if not executable.is_file():
        raise FileNotFoundError(f"Release executable not found: {executable}")

    build_inputs = [
        path
        for root in (project_dir / "main", project_dir / "scripts")
        for path in root.rglob("*")
        if path.is_file()
    ]
    build_inputs.extend(
        [project_dir / "CMakeLists.txt", project_dir / "app.yaml"]
    )
    newest_input = max(path.stat().st_mtime_ns for path in build_inputs)
    if executable.stat().st_mtime_ns < newest_input:
        raise RuntimeError(
            "Release executable is older than project sources; rebuild first"
        )

    extra_files = {}
    dynamic_libraries = project_dir / "build" / "dl_lib"
    libraries = list(dynamic_libraries.glob("*.so*"))
    if not dynamic_libraries.is_dir() or not libraries:
        raise FileNotFoundError(
            f"Release dynamic libraries not found: {dynamic_libraries}"
        )
    extra_files[str(dynamic_libraries)] = "dl_lib"

    output = Path(pack(
        str(project_dir),
        str(executable),
        extra_files=extra_files,
    ))
    normalize_archive_modes(output)
    update_release_info(project_dir, output)
    print(f"-- release complete, file: {output}")


if __name__ == "__main__":
    main()
