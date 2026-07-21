# 源码与运行包来源说明

本交付以 Git 提交 `54e0f94f808de9f750e9a49f6585e478526db9d2` 为唯一运行基线，该提交带有标签 `v1.4.0-rc1`，并已完成 MaixCAM Pro 实机运行验证。交付分支 `delivery/chinese-final` 只增加中文教学注释、说明文档、答辩材料和 Codex Skill，不移动原标签，不修改算法表达式、门限、UART 帧、引脚、控制参数或执行顺序。

机身安装包 `rectangle_tracker_cpp_v1.4.0.zip` 的 SHA-256 为：

```text
40c4ae5a3eb81d5e4559f92c2a8068df6d5a503e46f8c421b1650f7f3ec2633f
```

包内主程序 `rectangle_tracker_cpp` 的 SHA-256 为：

```text
6e54723a507ff5a6848bcf5f566f29b8acce28ddc94ab05aad2870ead6af3035
```

这两个哈希必须与最终交付目录中的文件一致。中文注释版源码可以重新编译，但在没有重新完成同等真机回归前，不应覆盖上述已验证运行包。

项目自有源码范围包括 `main/`、`CMakeLists.txt`、`app.yaml`、`scripts/`、`tests/` 和本仓库文档。`dl_lib/*.so`、MaixCDK SDK、OpenCV 以及设备系统库属于第三方依赖，不是本项目源代码；交付中只为运行保留必要动态库，不对其反编译或重新授权。

当前能力边界必须如实说明：距离估计最大仍钳制为 `1500 mm`，因此 2 m 处即使成功识别矩形，也不代表激光纵向补偿已完成 2 m 标定；视觉端当前输出矩形中心与云台命令，没有实现 E 题发挥部分的半径 6 cm 圆弧轨迹发生器。
