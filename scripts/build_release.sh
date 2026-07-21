#!/usr/bin/env bash

set -eu

if ! command -v maixcdk >/dev/null 2>&1; then
    echo "error: maixcdk was not found in PATH" >&2
    echo "install MaixCDK requirements and run this script from Linux/WSL2" >&2
    exit 127
fi

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
project_dir=$(CDPATH= cd -- "$script_dir/.." && pwd)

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
