# 本文件声明 MaixCDK 组件的源码、头文件和依赖。OpenCV 用于轮廓与几何计算，
# vision/peripheral/basic 分别提供摄像头显示、UART 和基础运行时接口。
list(APPEND ADD_INCLUDE "include")
list(APPEND ADD_PRIVATE_INCLUDE "")

append_srcs_dir(ADD_SRCS "src")

list(APPEND ADD_REQUIREMENTS basic vision peripheral opencv)

register_component()

# MaixCDK 的 release 默认偏向体积优化；视觉热路径需要完整 -O3，避免轮廓、
# 几何关联和控制计算因 -Os 损失吞吐。这里只改变本应用目标，不改变 SDK 依赖。
target_compile_options(main PRIVATE -O3)
