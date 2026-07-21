#!/usr/bin/env python3

# 生成给队友或评审电脑保存的完整交付压缩包。
# 与“机身安装 ZIP”不同，完整交付包同时包含源码、发布目录、构建说明和哈希。
# 脚本主动排除 .git、build、dist 中间目录和缓存，避免把历史垃圾或私密仓库元数据带出。

import hashlib
from pathlib import Path
import re
import stat
import zipfile


SDK_COMMIT = "2a0502ecb20e5695b28580b3689492b7a228f9e4"
EXCLUDED_PARTS = {".git", "build", "dist", ".build", "__pycache__"}


def sha256(path: Path) -> str:
    # 以 1 MiB 为块计算文件指纹，用于传输后确认文件没有损坏。
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def add_bytes(
    archive: zipfile.ZipFile,
    name: str,
    data: bytes,
    mode: int = 0o644,
) -> None:
    # 向 ZIP 写入字节，并显式保存 Linux 文件类型和权限。
    info = zipfile.ZipInfo(name)
    info.create_system = 3
    info.compress_type = zipfile.ZIP_DEFLATED
    info.external_attr = (stat.S_IFREG | mode) << 16
    archive.writestr(info, data)


def add_file(
    archive: zipfile.ZipFile,
    source: Path,
    name: str,
    mode: int = 0o644,
) -> None:
    add_bytes(archive, name, source.read_bytes(), mode)


def source_files(project_dir: Path):
    # 按稳定顺序枚举项目自有源码，跳过构建产物和版本库内部文件。
    for path in sorted(project_dir.rglob("*")):
        if not path.is_file():
            continue
        relative = path.relative_to(project_dir)
        if any(part in EXCLUDED_PARTS for part in relative.parts):
            continue
        yield path, relative


def main() -> None:
    # 核对必需产物，组装 release/source，最后写入可追溯清单。
    project_dir = Path(__file__).resolve().parent.parent
    app_text = (project_dir / "app.yaml").read_text(encoding="utf-8")
    match = re.search(r"^version:\s*(\S+)\s*$", app_text, re.MULTILINE)
    if match is None:
        raise RuntimeError("app.yaml does not contain a version")
    version = match.group(1)

    install_zip = project_dir / "dist" / f"rectangle_tracker_cpp_v{version}.zip"
    release_dir = project_dir / "dist" / "rectangle_tracker_cpp_release"
    release_info = project_dir / "dist" / f"release_info_v{version}.yaml"
    executable = release_dir / "rectangle_tracker_cpp"
    for required in (install_zip, release_dir, release_info, executable):
        if not required.exists():
            raise FileNotFoundError(f"Delivery input not found: {required}")

    output = project_dir.parent / f"maixcam_pro_rectangle_cpp_delivery_v{version}.zip"
    with zipfile.ZipFile(output, "w") as archive:
        add_file(
            archive,
            install_zip,
            f"release/{install_zip.name}",
        )
        add_file(
            archive,
            release_info,
            f"release/{release_info.name}",
        )
        for path in sorted(release_dir.rglob("*")):
            if not path.is_file():
                continue
            relative = path.relative_to(release_dir).as_posix()
            executable_mode = (
                relative == "rectangle_tracker_cpp"
                or relative.startswith("dl_lib/")
            )
            add_file(
                archive,
                path,
                f"release/rectangle_tracker_cpp_release/{relative}",
                0o755 if executable_mode else 0o644,
            )
        for path, relative in source_files(project_dir):
            source_mode = 0o755 if path.suffix in {".sh", ".py"} else 0o644
            add_file(
                archive,
                path,
                f"source/{relative.as_posix()}",
                source_mode,
            )
        add_file(archive, project_dir / "README_CN.md", "README_CN.md")
        sums = (
            f"{sha256(install_zip)}  release/{install_zip.name}\n"
            f"{sha256(executable)}  "
            "release/rectangle_tracker_cpp_release/rectangle_tracker_cpp\n\n"
            f"MaixCDK commit: {SDK_COMMIT}\n"
            "Target: maixcam (MaixCAM Pro runtime)\n"
            "Build type: Release (-O3)\n"
        )
        add_bytes(archive, "SHA256SUMS.txt", sums.encode("utf-8"))

    print(f"-- delivery complete, file: {output}")


if __name__ == "__main__":
    main()
