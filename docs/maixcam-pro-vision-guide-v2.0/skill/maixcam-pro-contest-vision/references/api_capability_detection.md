# API 能力探测

## 为什么探测

官网主分支、设备出厂镜像、已安装运行库、MaixVision 代码提示和项目固定的 MaixCDK 可能处于不同版本。名称出现在文档中不代表目标板能导入、构造或正确运行。

## 三级能力

| 等级 | 定义 | 示例证据 |
| --- | --- | --- |
| `present` | 模块、类、枚举或方法可发现 | `import`、`hasattr`、`dir`、固定头文件声明 |
| `constructible` | 使用安全参数成功创建对象 | 不改变引脚电平、不启动 PWM 输出的构造 smoke test |
| `functional` | 在目标硬件上执行最小功能并验证输出语义 | 读帧、一次推理、UART loopback、模型输出检查 |

报告最高通过等级和失败原因。不要把 `present` 写成“已支持”。

## 默认探测

运行：

```bash
python3 scripts/probe_maixpy_capabilities.py --output capability.json
```

默认探测只导入模块、读取公开版本信息和检查符号，不打开相机、NPU、UART、GPIO、PWM、WDT 或网络。输出不包含 hostname、用户名、IP、MAC、SSID、序列号和设备唯一 ID。

只有在硬件条件允许时显式运行：

```bash
python3 scripts/probe_maixpy_capabilities.py --camera-smoke
python3 scripts/probe_maixpy_capabilities.py --npu-model /root/models/example.mud
python3 scripts/probe_maixpy_capabilities.py --list-uart
```

`--camera-smoke` 只读有限帧并立即关闭。`--npu-model` 只加载用户指定模型，不猜测系统模型。`--list-uart` 只列设备，不写数据。

## Python 探测项目

至少检查：

- Python、Maix 包版本来源和导入路径；
- `camera.list_devices`、`get_device_name`、`Camera` 以及宽高、格式、FPS、buff_num、曝光、增益、AWB、skip_frames 等符号；
- `image.Format` 和 `Image` 的格式转换、ROI、形态学、色块、线、圆、矩形、模板、关键点、位移、AprilTag、QR、条码能力；
- `image2cv`、`cv2image` 和 QR 硬件检测器是否存在；
- `nn` 中 MaixCAM Pro 实际存在的分类、YOLO、pose、seg、OBB、NanoTrack 等类；
- `tracker.ByteTracker`；
- `sys.memory_info`、CPU/NPU 频率或使用率等公开诊断；
- `uart`、`pinmap`、`pwm`、`gpio`、`wdt`、`app` 和 `time` 的必要符号；
- OpenCV 和 NumPy 版本，但不自动安装依赖。

符号表是候选清单，最终以脚本输出和最小功能验证为准。对 MaixCAM Pro 的 NanoTrack 等能力执行实际探测；不要仅因类名出现在主分支文档或运行库中就加载。

## 相机最小功能验证

1. 确认没有其它应用、MaixVision 任务或进程占用相机。
2. 用低风险分辨率和默认格式创建相机。
3. 读取有限帧，检查尺寸、格式和非空数据。
4. 记录构造参数、实际属性、读帧耗时和异常。
5. 关闭相机并确认资源释放。
6. 再分别测试目标格式、分辨率、FPS 和缓冲，不一次改变多个变量。

探测不能证明真实采集 FPS 或帧龄；性能需按 benchmark 文档测量。

## NPU 最小功能验证

1. 计算模型和 `.mud` SHA256。
2. 解析 `.mud`，确认相对模型路径、类型、输入格式、mean、scale 和 labels。
3. 检查所需类存在。
4. 只加载用户指定模型并运行固定测试图。
5. 核对输出数量、坐标范围、类别顺序、置信度和源图关联。
6. 分别验证 `dual_buff=False/True`，明确第一帧空结果和上一帧语义。
7. 记录内存变化和释放行为。

硬件 QR 检测器、NPU 双缓冲和新 YOLO 类均可能受版本约束。把官网版本说明写入证据矩阵，再用设备验证。

## UART 与引脚探测

默认仅检查模块和列设备。执行功能验证时：

1. 对照 MaixCAM Pro 当前引脚图，确认 3.3 V 逻辑和目标 UART 的 TX/RX；
2. 保持测试引脚与未知电路断开，先列出 UART 和查询现有 pinmap；
3. 检查候选引脚是否已被系统功能、LED、SPI、PWM 或其它进程占用；
4. 只有在人工确认接线后才做 TX 监听或 3.3 V 物理 loopback；
5. 检查打开、返回值、短写、部分读取、有限超时和输入缓冲上限；
6. 在正常与异常路径关闭句柄、释放所有权，并记录是否需要恢复 pinmap。

## MaixCDK 探测

对 C++ 使用两级验证：

1. **编译探针**：固定 MaixCDK commit，包含目标头文件，编译最小程序，验证命名空间、签名和链接依赖。
2. **板端 smoke test**：部署只读程序，查询版本/内存或有限读帧，记录 ELF 架构、动态依赖、返回码和日志。

不要用本机 OpenCV 成功编译推断交叉编译目标也具备相同模块。检查 `CMakeLists.txt`、组件依赖、sysroot 库和目标 ABI。

## 能力矩阵字段

在项目自己的能力矩阵中记录：`capability_id`、平台、运行库、API、等级、探测方法、结果、失败、替代方案、证据和日期。

## 降级策略

- 新 API 不存在：使用同版本已有 API 或局部兼容层；不要伪造同名空实现。
- 硬件加速不可用：保留 CPU 基线并重新测帧预算。
- 模型类不存在：选择已支持模型类型或固定兼容运行库，不在比赛前盲目升级。
- 相机模式失败：回到已验证档位并重新标定坐标。
- UART 不可用：停止新写入，关闭句柄并释放引脚所有权；先修复电气条件或 pinmap，不吞掉底层错误。

兼容层必须小、可测试、记录被兼容的确切版本，并在底层错误时显式失败。
