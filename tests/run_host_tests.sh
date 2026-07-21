#!/usr/bin/env bash

# 在普通电脑运行核心算法回归，不需要连接 MaixCAM Pro。第一组编译视觉算法并链接
# 系统 OpenCV；第二组用 tests/stubs 代替真机 UART/引脚 API，检查协议和控制状态机。
# 这些测试不能替代真机光学标定，但能快速发现代码改动造成的确定性回归。

set -eu

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
project_dir=$(CDPATH= cd -- "$script_dir/.." && pwd)
# 所有临时二进制放入被 Git 忽略的 .build，避免污染交付源码。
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
