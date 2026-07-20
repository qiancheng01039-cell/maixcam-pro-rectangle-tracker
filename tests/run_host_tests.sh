#!/usr/bin/env bash

set -eu

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
project_dir=$(CDPATH= cd -- "$script_dir/.." && pwd)
build_dir="$script_dir/.build"
mkdir -p "$build_dir"

cxx=${CXX:-g++}
opencv_flags=$(pkg-config --cflags --libs opencv4)

# shellcheck disable=SC2086
"$cxx" -std=c++17 -O2 -Wall -Wextra \
    -I"$project_dir/main/include" \
    "$project_dir/main/src/vision.cpp" \
    "$script_dir/vision_host_test.cpp" \
    $opencv_flags \
    -o "$build_dir/vision_host_test"

"$build_dir/vision_host_test"

# Compile control.cpp against narrow host stubs so these tests exercise the
# production protocol and state machine without opening MaixCAM hardware.
# shellcheck disable=SC2086
"$cxx" -std=c++17 -O2 -Wall -Wextra -pthread \
    -I"$script_dir/stubs" \
    -I"$project_dir/main/include" \
    "$project_dir/main/src/control.cpp" \
    "$script_dir/control_host_test.cpp" \
    $opencv_flags \
    -o "$build_dir/control_host_test"

"$build_dir/control_host_test"
