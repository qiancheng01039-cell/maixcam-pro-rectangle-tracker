#!/usr/bin/env bash

# 一键发布入口，只能在 Linux/WSL2 的 MaixCDK 环境执行。脚本按顺序完成：
# 主机回归 -> 核对/补丁 SDK -> 清理旧构建 -> RISC-V Release 编译 -> 安装 ZIP 打包。
# set -e 表示任一步失败立即停止，避免把半成品误当成可烧录版本；set -u 会把未定义
# 变量当错误，防止路径拼错后在意外目录执行命令。

set -eu

# command -v 只检查工具是否存在，不启动编译。错误提示明确告诉初学者该去哪个环境。
if ! command -v maixcdk >/dev/null 2>&1; then
    echo "error: maixcdk was not found in PATH" >&2
    echo "install MaixCDK requirements and run this script from Linux/WSL2" >&2
    exit 127
fi

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
project_dir=$(CDPATH= cd -- "$script_dir/.." && pwd)

# 优先使用用户显式指定的 SDK；否则寻找项目旁边的 MaixCDK，保证构建路径可复现。
if [ -z "${MAIXCDK_PATH:-}" ]; then
    sibling_sdk="$project_dir/../MaixCDK"
    if [ -f "$sibling_sdk/tools/cmake/project.py" ]; then
        MAIXCDK_PATH=$sibling_sdk
        export MAIXCDK_PATH
    else
        echo "error: MAIXCDK_PATH is not set and no sibling MaixCDK checkout was found" >&2
        echo 'example: export MAIXCDK_PATH="$HOME/work/MaixCDK"' >&2
        exit 2
    fi
fi

if [ ! -f "$MAIXCDK_PATH/tools/cmake/project.py" ]; then
    echo "error: MAIXCDK_PATH is not a valid MaixCDK checkout: $MAIXCDK_PATH" >&2
    exit 2
fi

cd "$project_dir"
version=$(awk '$1 == "version:" { print $2; exit }' app.yaml)
if [ -z "$version" ]; then
    echo "error: app.yaml does not contain a version" >&2
    exit 2
fi

echo "==> Running host regression tests"
bash "$project_dir/tests/run_host_tests.sh"

echo "==> MaixCDK: $MAIXCDK_PATH"
python3 "$script_dir/patch_maixcdk.py" "$MAIXCDK_PATH"
if [ "${CLEAN_BUILD:-1}" = "1" ]; then
    echo "==> Cleaning stale build state"
    maixcdk distclean
fi
echo "==> Building rectangle_tracker_cpp for MaixCAM/MaixCAM Pro"
maixcdk build -p maixcam --toolchain-id default --build-type Release

echo "==> Creating release package"
python3 "$script_dir/package_release.py"

echo "==> Done"
echo "Binary directory: $project_dir/dist/rectangle_tracker_cpp_release"
echo "Install package:  $project_dir/dist/rectangle_tracker_cpp_v${version}.zip"
