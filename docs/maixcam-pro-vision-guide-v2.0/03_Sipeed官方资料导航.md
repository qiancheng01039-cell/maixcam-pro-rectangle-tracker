# Sipeed 官方资料导航：MaixCAM Pro 专用版

> 公开版 v2.0 配套资料。本文只整理 MaixCAM Pro 视觉开发实际需要的 Sipeed 官方资料，不复述整个 Maix 系列产品线，也不复制官方教程全文。

## 1. 范围、版本与证据

### 1.1 固定的官方资料快照

本文依据 2026-07-26 核对的两个 Sipeed 官方仓库快照整理：

| 仓库 | 固定提交 | 提交时间 | 不可变入口 |
| --- | --- | --- | --- |
| MaixPy | `9ce918e6f3e17b882535186c48d28803481ca40e` | 2026-07-23 | [MaixPy@9ce918e](https://github.com/sipeed/MaixPy/tree/9ce918e6f3e17b882535186c48d28803481ca40e) |
| MaixCDK | `2a0502ecb20e5695b28580b3689492b7a228f9e4` | 2026-07-17 | [MaixCDK@2a0502e](https://github.com/sipeed/MaixCDK/tree/2a0502ecb20e5695b28580b3689492b7a228f9e4) |

仓库路径均相对于对应仓库根目录。在线页面、固件、内置模型和工具会继续更新；正式项目还应记录设备系统版本、MaixPy 版本、MaixCDK 提交、相机模组、镜头、模型 SHA-256 和应用包 SHA-256。

### 1.2 唯一需要记住的平台排除提示

MaixCAM Pro 的 MaixCDK 构建目标是 `maixcam`，NPU 模型实际载荷是 `.cvimodel`，并由 `.mud` 描述。不要给 Pro 使用其它设备的系统镜像、引脚图、构建目标或 `.axmodel`。本文后续不再展开其它平台。

### 1.3 资料优先级

遇到教程、API 和设备行为不一致时，按以下顺序收敛：

1. 目标 MaixCAM Pro 上的最小功能测试和可观察行为；
2. 与设备运行库匹配的自动生成 API、C++ 头文件和 Release 说明；
3. 同版本官方教程和官方例程；
4. README 性能表、旧文章和搜索结果。

“方法存在”不等于“当前固件行为可用”。能力核验应区分：

- 符号存在；
- 参数可调用或对象可构造；
- 真实硬件行为达到预期。

### 1.4 官方入口

- [MaixCAM Pro 硬件资料](https://wiki.sipeed.com/maixcam-pro)
- [MaixCAM Pro 详细硬件页](https://wiki.sipeed.com/hardware/zh/maixcam/maixcam_pro.html)
- [MaixPy 文档](https://wiki.sipeed.com/maixpy/)
- [MaixPy API](https://wiki.sipeed.com/maixpy/api/index.html)
- [MaixPy 官方仓库](https://github.com/sipeed/MaixPy)
- [MaixPy Releases 和系统镜像](https://github.com/sipeed/MaixPy/releases)
- [MaixCDK 文档](https://wiki.sipeed.com/maixcdk/)
- [MaixCDK API](https://wiki.sipeed.com/maixcdk/api/index.html)
- [MaixCDK 官方仓库](https://github.com/sipeed/MaixCDK)

## 2. MaixCAM Pro 硬件身份与上手路线

### 2.1 开始开发前固定硬件身份

至少记录：

```text
board=MaixCAM Pro
soc=SG2002
system_image=
maixpy_version=
camera_sensor=
lens=
focus_position=
display=
power_supply=
attached_controller=
```

官方概览可确认 Pro 使用 256 MB DDR3、约 1 TOPS INT8 NPU 和 2.4 英寸 640x480 电容触摸屏。这些是平台能力概览，不代表某个应用可使用全部内存，也不代表某模型的端到端帧率。

涉及以下内容时必须回到 Pro 硬件页，而不能只看通用软件教程：

- 扩展排针和引脚编号；
- 屏幕型号与分辨率；
- 板载照明、IMU、RTC、PMU；
- 电源、电池、充电和电压；
- 摄像头模组、排线方向和外壳拆装；
- 系统镜像文件名。

### 2.2 快速开始

官方把 MaixCAM Pro 放在 MaixCAM 软件快速开始路线中：

- 仓库：`docs/doc/zh/README_MaixCAM.md`
- 网页：[MaixCAM Pro 快速开始（官方共用页面）](https://wiki.sipeed.com/maixpy/doc/zh/README_MaixCAM.html)

该页覆盖 TF 卡、上电、联网、运行库、内置应用、终端和 MaixVision。执行时仍要坚持 Pro 专属边界：

- 系统镜像文件名必须明确包含 `maixcam-pro`；
- 屏幕、引脚和外壳图片以 Pro 硬件页为准；
- 固件过旧时，教程中的应用或 API 可能不存在；
- 首次运行前先升级匹配的运行库，再验证最小相机程序；
- 不在公开日志中保留 Wi-Fi 密码、设备标识或账号信息。

### 2.3 MaixVision

- 仓库：`docs/doc/zh/basic/maixvision.md`
- 网页：[MaixVision](https://wiki.sipeed.com/maixpy/doc/zh/basic/maixvision.html)

MaixVision 用于连接设备、运行代码、查看日志和预览画面。需要注意两个运行边界：

1. Launcher、已安装应用或上一次程序可能占用相机和屏幕，运行新程序前要释放资源。
2. `Display.show()` 在连接 MaixVision 时可能额外压缩并传输预览帧，正式性能测量应关闭预览，或者明确把预览成本计入被测产品。

## 3. 系统、终端、升级与 Python 包

### 3.1 系统烧录和升级

- 仓库：`docs/doc/zh/basic/upgrade.md`
- 网页：[升级和烧录系统](https://wiki.sipeed.com/maixpy/doc/zh/basic/upgrade.html)
- 镜像：[MaixPy Releases](https://github.com/sipeed/MaixPy/releases)

Pro 只使用明确标为 `maixcam-pro` 的系统镜像。烧录前备份：

- `/maixapp` 中的应用和配置；
- `/root` 中的模型、标签、标定、日志和自学习特征；
- UART 协议配置、引脚映射和安全限值；
- 当前已通过验收的系统镜像与应用包哈希。

比赛或交付前不要无计划追随最新版。先在备用卡或备用设备验证相机、屏幕、模型、外设和应用启动，再更新主设备。

### 3.2 Linux 和终端

- 仓库：`docs/doc/zh/basic/linux_basic.md`
- 网页：[Linux 基础](https://wiki.sipeed.com/maixpy/doc/zh/basic/linux_basic.html)

终端用于检查版本、文件、进程、日志、动态依赖和设备节点。公开发布时删除：

- 设备账号与口令；
- 无线网络信息；
- 私人主机名、IP、设备 ID；
- 个人绝对路径；
- SSH 私钥、令牌和服务凭据。

### 3.3 MaixPy 与第三方 Python 包

- 运行库更新：`docs/doc/zh/basic/maixpy_upgrade.md`
- 第三方包：`docs/doc/zh/basic/python_pkgs.md`
- 网页：[更新 MaixPy](https://wiki.sipeed.com/maixpy/doc/zh/basic/maixpy_upgrade.html)、[额外 Python 包](https://wiki.sipeed.com/maixpy/doc/zh/basic/python_pkgs.html)

MaixCAM Pro 是 RISC-V Linux 环境。纯 Python 包通常更容易移植；带 C/C++ 扩展的普通 Windows、x86_64 Linux 或 ARM wheel 不能直接使用。若包没有匹配架构产物，需要交叉编译并检查动态库依赖。

只更新 MaixPy 包之前，应查看 Release 是否同时要求新的系统、驱动或底层库。API 文档来自主分支时，不能自动代表设备上安装的旧运行库。

## 4. 相机

### 4.1 官方资料

- 教程：`docs/doc/zh/vision/camera.md`
- 网页：[摄像头使用](https://wiki.sipeed.com/maixpy/doc/zh/vision/camera.html)
- API：[maix.camera](https://wiki.sipeed.com/maixpy/api/maix/camera.html)
- MaixPy 例程：`examples/vision/camera/camera_capture.py`
- MaixCDK API：`docs/api/maix/camera.md`
- MaixCDK 头文件：`components/vision/include/maix_camera.hpp`
- MaixCDK 例程：`examples/camera_display/`

### 4.2 需要确认的相机契约

每个项目都应固定：

```text
sensor=
capture_width=
capture_height=
requested_fps=
readback_width_height_format=
image_format=
buffer_count=
exposure_mode=
exposure_us=
gain=
white_balance=
processing_width_height=
```

官方相机教程列出 GC4653、OS04A10 等模组的若干传感器档位。它们不是所有 Pro 套装的共同保证；必须先确认实际模组，再读取实际宽、高和格式，并用墙钟测量真实读帧吞吐。

### 4.3 格式选择

- 几何、边缘、阈值和形状任务优先评估 `FMT_GRAYSCALE`，避免保留不使用的色度和转换。
- 颜色阈值、红心、彩色光斑等任务使用 RGB/BGR/YUV，并通过已知红蓝物体确认通道顺序。
- 视频编码或特定硬件路径可评估 `FMT_YVU420SP` 等 YUV 格式，但算法侧必须明确平面布局和色度顺序。
- 不因显示需要彩色，就强迫主算法全程处理彩色；算法图和显示图可以分开。

### 4.4 FPS、缓冲与帧龄

以下数值不能混写：

1. 构造相机时请求的 FPS；
2. 相机对象回读或配置 FPS；
3. `read()` 实际吞吐；
4. 完整视觉循环吞吐；
5. 屏幕显示率；
6. 从曝光到控制输出的帧龄。

增加缓冲可能提高吞吐，也可能让控制看到更旧的图像。相机教程还提示，在 MaixCAM Pro 所属平台上，即使请求较少缓冲，内部实现仍可能保留额外缓存和读图延迟。因此不能把 `buff_num=1` 写成“零缓存、零延迟”。

`skip_frames` 用于启动阶段等待自动曝光等状态稳定，不是运行期清除积压帧的通用方法。任何清缓冲 API 都应在目标固件验证真实效果，不能只检查方法是否存在。

### 4.5 曝光、增益、白平衡和焦点

自动参数适合快速预览，但颜色阈值、精密测量和可重复评测应记录并固定最终策略。手动设置某项参数可能改变自动控制状态，需按当前 API 文档确认。

更换镜头、重新对焦、改变相机模组、分辨率、裁剪或高速传感器模式后，应重新验证：

- 视场和目标最小像素；
- 运动模糊；
- 颜色分布；
- 内参和畸变；
- 相机到机构的外参。

## 5. 图像、显示、OpenCV 与内存

### 5.1 Image API

- 教程：`docs/doc/zh/vision/image_ops.md`
- 网页：[图像基础操作](https://wiki.sipeed.com/maixpy/doc/zh/vision/image_ops.html)
- API：[maix.image](https://wiki.sipeed.com/maixpy/api/maix/image.html)
- 例程：`examples/vision/image_basic/`
- C++ 头文件：`components/vision/include/maix_image.hpp`、`maix_image_def.hpp`

正确的教程路由是 `vision/image_ops.html`，不是旧的 `vision/image.html`。

`resize()`、`crop()`、`rotate()`、`copy()`、`to_format()` 等操作通常得到新图像；`to_bytes()` 默认得到独立字节对象。高帧率项目要画出完整内存路径：

```text
camera buffer
  -> maix.image.Image
  -> crop/resize/format conversion
  -> NumPy/OpenCV or NPU input
  -> result overlay
  -> display/encoder
```

对每一步记录格式、尺寸、是否分配、是否复制、对象寿命和线程所有者。

### 5.2 显示

- 教程：`docs/doc/zh/vision/display.md`
- 网页：[屏幕使用](https://wiki.sipeed.com/maixpy/doc/zh/vision/display.html)
- API：[maix.display](https://wiki.sipeed.com/maixpy/api/maix/display.html)
- 例程：`examples/vision/display/`

MaixCAM Pro 自带屏幕为 640x480。处理尺寸无需与屏幕相同：可以在较低分辨率上检测，在原图 ROI 精化，再把结果映射到显示坐标。

分别测量无显示、有绘制、LCD 显示、LCD 加 MaixVision 预览，才能判断瓶颈。不要把显示调用耗时、视觉耗时和相机等待混成一个平均 FPS。

### 5.3 OpenCV

- 教程：`docs/doc/zh/vision/opencv.md`
- 网页：[使用 OpenCV](https://wiki.sipeed.com/maixpy/doc/zh/vision/opencv.html)
- 例程：`examples/vision/opencv/`
- C++ 转换：`components/vision/include/maix_image_cv.hpp`

OpenCV 算法主要在 CPU 上运行。官方建议优先评估已有的 `maix` 接口，但不能反推为每个 `maix.image` 函数都由硬件加速；必须测量。

Image/OpenCV 互转时重点确认：

- `ensure_bgr=True` 是否发生颜色转换；
- `copy=True` 是否新增整帧复制；
- `copy=False` 借用的是 RGB 还是 BGR 语义；
- NumPy 的 shape、stride、连续性和 dtype；
- 源数组或源 Image 是否活到借用者使用结束；
- 线程间是否存在同时修改或提前释放。

零复制必须证明寿命、通道、可写性、stride 和线程所有权。只写 `copy=False` 不构成安全优化。

### 5.4 内存

- 教程：`docs/doc/zh/pro/memory.md`
- 网页：[内存使用说明](https://wiki.sipeed.com/maixpy/doc/zh/pro/memory.html)

Linux 用户空间内存与相机/NPU 使用的连续内存区域不是同一个数。测量模型加载、相机缓冲、显示、视频编码和临时图像时，应同时记录系统内存接口中的用户区与 CMM/连续内存相关信息。

## 6. MaixCAM Pro 传统视觉官方入口

### 6.1 官方页面和例程

| 能力 | 官方页面 | 例程 | 使用边界 |
| --- | --- | --- | --- |
| 色块与连通区域 | [find_blobs](https://wiki.sipeed.com/maixpy/doc/zh/vision/find_blobs.html) | `examples/vision/image_basic/find_blobs.py` | LAB 阈值、ROI、面积和像素过滤；依赖光照、曝光和白平衡 |
| 色线回归与巡线 | [line_tracking](https://wiki.sipeed.com/maixpy/doc/zh/vision/line_tracking.html) | `examples/vision/image_basic/line_tracking.py` | 灰度可提高速度，灰度阈值只有亮度分量有效 |
| 边缘 | [image_ops](https://wiki.sipeed.com/maixpy/doc/zh/vision/image_ops.html) | `examples/vision/image_basic/find_edges.py` | 先平滑和限定 ROI；阈值随噪声与尺度变化 |
| 直线 | [image API](https://wiki.sipeed.com/maixpy/api/maix/image.html) | `find_lines.py` | Hough/线段结果还需长度、方向、支撑和几何关系验证 |
| 矩形 | [image API](https://wiki.sipeed.com/maixpy/api/maix/image.html) | `find_rects.py` | 包围框不自动证明目标为矩形；检查凸性、角度和边缘支撑 |
| 圆 | [image API](https://wiki.sipeed.com/maixpy/api/maix/image.html) | `find_circles.py` | 半径、圆度、可见弧和拟合残差都要约束 |
| AprilTag | [apriltag](https://wiki.sipeed.com/maixpy/doc/zh/vision/apriltag.html) | `find_apriltags.py` | 标签尺寸、相机内参与坐标系决定物理意义 |
| 二维码 | [qrcode](https://wiki.sipeed.com/maixpy/doc/zh/vision/qrcode.html) | `find_qrcodes.py`、`find_qrcodes_faster.py` | 软件/硬件路径有版本门槛，ROI 和最小像素很重要 |
| 一维条码 | [find_barcodes](https://wiki.sipeed.com/maixpy/doc/zh/vision/find_barcodes.html) | `find_barcodes.py` | 目标需占足够横向像素，先限定 ROI 和支持类型 |

### 6.2 选择顺序

对可控比赛或工业场景，优先利用最强结构：

1. 能控制照明和颜色：颜色阈值、连通域、几何过滤；
2. 有清晰边缘和形状：边缘、轮廓、直线/圆/矩形拟合；
3. 允许放置标志：AprilTag 或二维码；
4. 有稳定平面纹理：模板或 OpenCV 局部特征；
5. 外观变化大、背景复杂：NPU 检测、分割、姿态或混合方案。

传统视觉并不等于低性能。它通常更可解释、标注成本更低，也更容易把像素几何精化到亚像素；其主要风险是光照、阈值和场景假设脆弱。

### 6.3 OpenCV 补充算法

板端 OpenCV 可用于：

- Otsu、自适应阈值、CLAHE；
- 轮廓层级、凸包、四边形近似；
- Hough/LSD、椭圆拟合、`minAreaRect`；
- ORB/AKAZE、模板匹配、单应性 RANSAC；
- Lucas-Kanade 光流、背景建模、相关滤波跟踪；
- `solvePnP`、IPPE、相机标定和畸变校正。

但 MaixCAM Pro 固件中的 OpenCV 构建不保证与电脑完整安装一致。对 `aruco`、`ximgproc`、legacy tracker 或 contrib 模块，先在板端做导入、符号和最小行为测试。

## 7. NPU 视觉、模型格式与算法入口

### 7.1 MaixCAM Pro 模型契约

MaixCAM Pro 的应用通常加载 `.mud`。MUD 描述：

- 实际 `.cvimodel` 文件；
- 模型类型；
- 输入颜色和布局；
- mean/scale 等预处理；
- 标签、anchors 或其它后处理元数据。

代码只保存 `.mud` 文件名还不够。每个模型应记录：

```text
mud_sha256=
cvimodel_sha256=
maixpy_version=
converter_image_or_tool_version=
input_width_height=
input_layout=
input_color_order=
mean_scale=
quantization=
output_nodes=
labels_and_order=
postprocess=
```

### 7.2 官方 AI 入口

| 任务 | 官方页面 | Pro 使用重点 |
| --- | --- | --- |
| AI 基础和模型库 | [vision/ai](https://wiki.sipeed.com/maixpy/doc/zh/vision/ai.html) | 在 MaixHub 筛选 `maixcam` 平台，优先跑系统内置或官方现成模型 |
| 图像分类 | [classify](https://wiki.sipeed.com/maixpy/doc/zh/vision/classify.html) | 分类只输出整图/ROI 类别；softmax 是否在模型内要与 API 参数一致 |
| YOLO 检测 | [yolov5](https://wiki.sipeed.com/maixpy/doc/zh/vision/yolov5.html) | 页面实际覆盖多代 YOLO；按当前 MaixPy 类和模型 MUD 决定版本 |
| 旋转框 | [detect_obb](https://wiki.sipeed.com/maixpy/doc/zh/vision/detect_obb.html) | 输出角度和旋转四角；仍不是精确轮廓或物理姿态 |
| 实例分割 | [segmentation](https://wiki.sipeed.com/maixpy/doc/zh/vision/segmentation.html) | 掩膜后处理和绘制可能占用明显 CPU/内存，分段测量 |
| 人体关键点 | [body_key_points](https://wiki.sipeed.com/maixpy/doc/zh/vision/body_key_points.html) | 关键点置信、遮挡和坐标映射要单独处理 |
| 人体姿态分类 | [body_pose_classification](https://wiki.sipeed.com/maixpy/doc/zh/vision/body_pose_classification.html) | 在关键点基础上分类；规则和类别是项目定义 |
| 手部关键点 | [hand_landmarks](https://wiki.sipeed.com/maixpy/doc/zh/vision/hand_landmarks.html) | 检查最低 MaixPy 版本和 INT8/BF16 模型选择 |
| 手势分类 | [hand_gesture_classification](https://wiki.sipeed.com/maixpy/doc/zh/vision/hand_gesture_classification.html) | 关键点加 LinearSVC，需自采数据并保存分类器版本 |
| 人脸检测 | [face_detection](https://wiki.sipeed.com/maixpy/doc/zh/vision/face_detection.html) | 模型、阈值、关键点和版本匹配 |
| 人脸关键点 | [face_landmarks](https://wiki.sipeed.com/maixpy/doc/zh/vision/face_landmarks.html) | 478 点模型有固件门槛，检查内置模型是否存在 |
| 人脸属性 | [face_emotion](https://wiki.sipeed.com/maixpy/doc/zh/vision/face_emotion.html) | 隐私、数据偏差、阈值和模型许可需单独处理 |
| 人脸识别 | [face_recognition](https://wiki.sipeed.com/maixpy/doc/zh/vision/face_recognition.html) | 登记库、特征模型、比较阈值和未知人拒绝分别验收 |
| OCR | [ocr](https://wiki.sipeed.com/maixpy/doc/zh/vision/ocr.html) | 区分文本检测与识别，检查字库、语言和最低版本 |
| 自学习分类 | [self_learn_classifier](https://wiki.sipeed.com/maixpy/doc/zh/vision/self_learn_classifier.html) | 适合受控背景的小样本现场学习；特征文件要版本化 |

### 7.3 YOLO 版本事实

固定官方快照中的统一检测接口和例程已经覆盖 YOLOv5、YOLOv8、YOLO11 和 YOLO26 的若干任务。不能仅凭“YOLO”二字替换模型文件：

- 不同类的构造函数和后处理可能不同；
- 检测、pose、seg、OBB 的输出节点不同；
- Ultralytics 更新会改变 ONNX 图和节点名；
- 模型输入尺寸、颜色、letterbox 和标签顺序必须匹配；
- 官方内置模型速度不等于你的自训练模型或完整应用速度。

### 7.4 `dual_buff`

- 教程：`docs/doc/zh/vision/dual_buff.md`
- 网页：[NPU dual_buff](https://wiki.sipeed.com/maixpy/doc/zh/vision/dual_buff.html)

双缓冲让 CPU 预/后处理和 NPU 推理流水并行，可能提高吞吐，但：

1. 当前调用返回的可能是上一调用输入的结果；
2. 需要双份缓冲并增加内存占用；
3. 控制系统会多出源帧错位和额外帧龄；
4. 其性能结论不适用于纯 OpenCV 或传统视觉。

控制项目启用双缓冲时，必须给输入帧和输出结果绑定源 frame id 与采集时间。无法可靠配对时，关闭双缓冲并测量实际差异。

## 8. 模型获取、训练与转换

### 8.1 推荐决策顺序

- 总入口：`docs/doc/zh/ai_model_converter/ai_model_deploy.md`
- 网页：[模型下载、调试和部署](https://wiki.sipeed.com/maixpy/doc/zh/ai_model_converter/ai_model_deploy.html)

按成本从低到高选择：

1. 系统 `/root/models` 中的匹配模型；
2. MaixHub 模型库中筛选 `maixcam` 的现成模型；
3. MaixHub 在线训练；
4. 官方支持框架的离线训练和 ONNX 导出；
5. 自定义 ONNX 模型转换；
6. MaixCDK 中新增模型封装。

### 8.2 MaixCAM Pro 转换路线

- 仓库：`docs/doc/zh/ai_model_converter/maixcam.md`
- 网页：[ONNX 转 MaixCAM Pro MUD（官方共用页面）](https://wiki.sipeed.com/maixpy/doc/zh/ai_model_converter/maixcam.html)
- 目标处理器：`cv181x`
- 实际模型载荷：`.cvimodel`
- 描述文件：`.mud`

转换流程至少保存：

- 原始训练权重和 ONNX SHA-256；
- ONNX opset、输入 shape 和输出节点；
- Docker 镜像或转换工具版本；
- 校准集文件清单与哈希；
- MLIR/转换日志和数值比较结果；
- 最终 MUD 与 cvimodel；
- 固定输入的电脑端、转换端和板端对齐结果。

转换工具通过只证明模型达到该工具的数值门槛，不证明真实数据精度、板端速度或闭环控制通过。

### 8.3 ONNX 节点、网页转换和 YOLO 自训练

- ONNX 节点裁剪：[onnx_export](https://wiki.sipeed.com/maixpy/doc/zh/ai_model_converter/onnx_export.html)
- 图形化转换：[web_converter](https://wiki.sipeed.com/maixpy/doc/zh/ai_model_converter/web_converter.html)
- MaixHub 在线训练：[maixhub_train](https://wiki.sipeed.com/maixpy/doc/zh/vision/maixhub_train.html)
- YOLO 离线训练：[customize_model_yolo](https://wiki.sipeed.com/maixpy/doc/zh/vision/customize_model_yolo.html)
- YOLO26/11/v8：[customize_model_yolov8](https://wiki.sipeed.com/maixpy/doc/zh/vision/customize_model_yolov8.html)
- YOLOv5：[customize_model_yolov5](https://wiki.sipeed.com/maixpy/doc/zh/vision/customize_model_yolov5.html)

网页转换器当前有任务类型限制。分类、分割、姿态、OBB 或特殊输出模型不应假设都能由网页工具处理，应按页面当前支持表选择手动流程。

YOLO 输出节点名对训练库版本敏感。官方教程中的节点只是固定版本起点；实际转换前用模型查看器或 ONNX 图确认，不能盲抄节点名。

### 8.4 数据集与量化

训练、验证、测试和 INT8 校准集承担不同职责：

- 相邻视频帧不能随机拆到训练和测试，防止场景泄漏；
- 校准集要覆盖真实曝光、背景、目标尺寸、颜色和运动模糊；
- 通用数据集可以验证转换流程，不能证明比赛目标精度；
- 困难负样本要包括相似外形、反光、阴影、遮挡和空场景；
- 模型升级后要重新跑相同的固定回归集。

## 9. MaixCAM Pro 跟踪与连续性

### 9.1 ByteTrack 多目标跟踪

- 教程：`docs/doc/zh/vision/object_track.md`
- 网页：[物体轨迹追踪和计数](https://wiki.sipeed.com/maixpy/doc/zh/vision/object_track.html)
- 例程：`examples/vision/tracker/tracker_bytetrack.py`、`tracker_bytetrack_count.py`
- API：MaixCDK `docs/api/maix/tracker.md`

ByteTrack 接收每帧检测结果并维护 ID。它不负责在检测器完全失效时凭空找回目标。`max_lost_buff_time` 等帧数参数会随真实视觉 FPS 改变物理时间，正式项目应换算并记录。

### 9.2 NanoTrack 单目标跟踪

- 教程：`docs/doc/zh/vision/self_learn_detector.md`
- 网页：[自学习检测跟踪器](https://wiki.sipeed.com/maixpy/doc/zh/vision/self_learn_detector.html)
- 例程：`examples/vision/ai_vision/nn_self_learn_tracker.py`

MaixCAM Pro 使用该页的 NanoTrack 路线。初始化框决定目标模板；目标离开局部搜索区域、遮挡过久或外观明显变化时可能无法重捕，因此需要独立的全局检测或有限恢复策略。

### 9.3 检测、关联、预测和恢复的职责

可靠连续性通常包含：

```text
global detection
  -> candidate verification
  -> temporal confirmation
  -> measured target
  -> prediction and ROI
  -> local detection / tracker
  -> gated association
  -> bounded hold
  -> global recovery or lost
```

每个输出记录：

- 本地 frame id；
- 源帧采集时间；
- `MEASURED`、`PREDICTED`、`HOLD` 或 `LOST`；
- 关联 ID；
- 测量年龄和连续漏检数；
- 置信度或不确定度；
- 控制是否允许使用。

屏幕可以保留旧框帮助观察，但旧框不能作为新测量发送给控制器。

## 10. Pinmap 与控制外设

### 10.1 Pinmap 是前置步骤

- 教程：`docs/doc/zh/peripheral/pinmap.md`
- 网页：[Pinmap](https://wiki.sipeed.com/maixpy/doc/zh/peripheral/pinmap.html)
- API：[maix.pinmap](https://wiki.sipeed.com/maixpy/api/maix/peripheral/pinmap.html)
- 例程：`examples/peripheral/pinmap/`
- Pro 硬件页：[引脚与接口](https://wiki.sipeed.com/hardware/zh/maixcam/maixcam_pro.html)

先看 Pro 引脚图，再设置复用，最后创建设备对象。记录物理针脚、软件名、复用功能、方向、电平、上拉/下拉、默认状态和退出状态。

MaixCAM Pro 所属平台的当前功能查询可能依赖软件记录，未由当前进程设置的引脚不一定能被准确报告。不能把查询结果当成完整硬件真值。

### 10.2 UART

- 教程：`docs/doc/zh/peripheral/uart.md`
- 网页：[UART](https://wiki.sipeed.com/maixpy/doc/zh/peripheral/uart.html)
- API：[maix.uart](https://wiki.sipeed.com/maixpy/api/maix/peripheral/uart.html)
- 例程：`examples/peripheral/uart/comm_uart.py`、`comm_uart_binary.py`、`comm_uart_callback.py`
- C++：`docs/api/maix/peripheral/uart.md`、`components/peripheral/include/maix_uart.hpp`

官方教程给出的 Pro 重点：

- UART0 常用 `A16(TX)`、`A17(RX)`，会输出启动日志，也是默认 Maix 协议串口之一；
- UART0 TX 与启动检测有关，外部电路在上电时拉低或向未上电设备灌电可能造成启动问题；
- 遇到 UART0 占用或上电问题，可评估 UART1，例如 `A19(TX)`、`A18(RX)`，但仍要先设置 Pinmap；
- 官方教程把 115200 列为常见验证值，其它波特率需按线长、接地和对端实测；
- 轮询读取和接收回调不要混用；回调线程需要同步和清晰的对象所有权。

电气要求：3.3 V 逻辑、TX/RX 交叉、可靠共地。串口是字节流，协议必须处理拆包、粘包、部分写、坏校验、超长帧和重启。

控制协议至少定义：

```text
magic / version / message_type / payload_length
session / sequence / timestamp_or_age
payload / checksum
units / coordinate_axes / signs
ack_semantics / timeout / STOP behavior
```

### 10.3 GPIO

- 教程：`docs/doc/zh/peripheral/gpio.md`
- 网页：[GPIO](https://wiki.sipeed.com/maixpy/doc/zh/peripheral/gpio.html)
- API：[maix.gpio](https://wiki.sipeed.com/maixpy/api/maix/peripheral/gpio.html)
- 例程：`examples/peripheral/gpio/`

GPIO 只作为有限电流逻辑信号，不能直接给电机、舵机、驱动器或激光供电。MaixCAM Pro 板载照明 LED 使用 `B3`、高电平使能；使用主动照明时仍要验证发热、曝光、规则允许性和退出后的默认状态。

### 10.4 PWM

- 教程：`docs/doc/zh/peripheral/pwm.md`
- 网页：[PWM](https://wiki.sipeed.com/maixpy/doc/zh/peripheral/pwm.html)
- 例程：`examples/peripheral/pwm/pwm_led.py`、`pwm_servo.py`

官方教程提醒部分 PWM 与 Wi-Fi SDIO 引脚资源冲突。驱动舵机时使用独立电源并共地，验证频率、脉宽范围、方向、软限位、调度抖动、程序退出电平和上电默认状态。

视觉程序通过 GPIO、UART 或 PWM 输出时，应明确引脚功能、时间戳、状态、有效期和退出默认电平；实时性要求超出 Linux 用户态能力时，只记录这一限制，不在本文扩展其它控制平台。

### 10.5 看门狗与安全退出

- 教程：`docs/doc/zh/peripheral/wdt.md`
- 网页：[WDT](https://wiki.sipeed.com/maixpy/doc/zh/peripheral/wdt.html)
- 例程：`examples/peripheral/wdt/wdt_demo.py`

应用超时要大于正常处理路径 P99，又必须小于项目允许的结果陈旧时间。相机故障、视觉结果陈旧、UART 断开、工作线程死亡和正常退出都要停止发布有效结果，并关闭或复位 MaixCAM Pro 端已打开的 UART、GPIO、PWM 与相机资源。

## 11. Maix 应用、安装与自启

### 11.1 MaixPy 应用

- 教程：`docs/doc/zh/basic/app.md`
- 网页：[应用开发和应用商店](https://wiki.sipeed.com/maixpy/doc/zh/basic/app.html)
- 自启：`docs/doc/zh/basic/auto_start.md`
- 网页：[应用开机自启](https://wiki.sipeed.com/maixpy/doc/zh/basic/auto_start.html)
- 官方工具：`examples/tools/set_autostart.py`

MaixPy 应用目录至少有 `app.yaml` 和 `main.py`。当前官方流程使用 `maixtool release` 打包，具体参数以安装版本的 `--help` 为准。

`app.yaml` 至少固定：

- 唯一小写 `id`；
- 名称、语义化版本、作者和说明；
- 入口需要的脚本、模型、标签和资源；
- `files` 白名单或 `exclude` 排除规则；
- 支持的 MaixCAM Pro 固件/运行库边界。

### 11.2 入口和资源退出

官方应用入口优先级为：

```text
main.sh -> main.py -> 与 app id 同名的可执行文件
```

主循环响应 `app.need_exit()`。退出顺序应先让执行器进入安全状态，再停止发布和工作线程，然后关闭 UART、编码器、显示和相机。不要让后台线程在相机对象释放后继续访问借用内存。

### 11.3 自启

优先在设备设置中选择已安装应用自启，或按官方教程使用 `/maixapp/auto_start.txt`。直接修改底层启动脚本会让 Launcher 或 MaixVision 难以停止应用，容易造成相机和屏幕持续占用。

自启验收至少覆盖：首次启动、重复启动、正常退出、异常退出、相机失败、UART 断开、设备重启和回退旧版本。

### 11.4 发布包检查

- ZIP 根目录没有多套一层；
- `app.yaml`、入口和应用 id 一致；
- 模型、标签、字体、配置和标定文件齐全；
- 不包含缓存、日志、数据集、测试录像、私钥或个人路径；
- C++ 可执行文件架构和动态依赖匹配；
- 最终打包后再计算 SHA-256；
- 保留已通过验收的 known-good 包和回退步骤。

## 12. MaixCDK C++：MaixCAM Pro 实际路线

### 12.1 何时使用 C++

- MaixPy 入口：`docs/doc/zh/source_code/maixcdk.md`
- 网页：[切换到 MaixCDK](https://wiki.sipeed.com/maixpy/doc/zh/source_code/maixcdk.html)
- MaixCDK 快速开始：`docs/doc_zh/README.md`
- 网页：[MaixCDK 快速开始](https://wiki.sipeed.com/maixcdk/doc/zh/)

MaixPy 大量 API 由 MaixCDK 自动生成。以下情况才值得迁移：

- 分段测量证明 Python 对象、循环、后处理或复制是主要瓶颈；
- 需要更精细的线程、内存和生命周期控制；
- 必需 API 只在 C++ 层提供；
- 延迟或稳定性目标无法由当前 MaixPy 实现满足。

迁移前先建立功能保留矩阵；C++ 重写不能自动删除检测器、恢复路径、显示、协议、安全门或标定。

### 12.2 构建环境和平台

固定快照的 MaixCDK 文档要求 Linux 构建主机，推荐 Ubuntu 20.04 或更高版本，并提供 Docker 路线：

- `docs/doc_zh/dev/docker/README.md`
- [Docker 构建环境](https://wiki.sipeed.com/maixcdk/doc/zh/dev/docker/)

MaixCAM Pro 使用：

```text
platform=maixcam
platform_file=platforms/maixcam.yaml
toolchain_prefix=riscv64-unknown-linux-musl-
```

正式构建选择与目标 MaixPy Release 匹配的 MaixCDK 提交，不长期依赖未固定的 `main`。Release 资产或说明中若记录了 MaixCDK 版本，按该提交 checkout。

### 12.3 查 API 的顺序

1. 读同主题 MaixPy 教程，确认官方推荐流程。
2. 查 `docs/api/maix/*.md` 自动生成 API。
3. 查 `components/*/include/*.hpp` 的签名、默认值、所有权和注释。
4. 查 `examples/` 最小例程。
5. 必要时查 `components/*/src` 和目标平台 port。

| 模块 | API 文档 | 头文件/入口 |
| --- | --- | --- |
| Camera | `docs/api/maix/camera.md` | `components/vision/include/maix_camera.hpp` |
| Image | `docs/api/maix/image.md` | `components/vision/include/maix_image.hpp` |
| OpenCV bridge | 同 Image 源码 | `components/vision/include/maix_image_cv.hpp` |
| Display | `docs/api/maix/display.md` | `components/vision/include/maix_display.hpp` |
| Tracker | `docs/api/maix/tracker.md` | `maix_tracker.hpp`、`maix_bytetrack.hpp` |
| UART | `docs/api/maix/peripheral/uart.md` | `components/peripheral/include/maix_uart.hpp` |
| Pinmap | `docs/api/maix/peripheral/pinmap.md` | `components/peripheral/include/maix_pinmap.hpp` |
| App | `docs/api/maix/app.md` | `components/basic/include/maix_app.hpp` |
| Protocol | `docs/api/maix/protocol.md` | `components/basic/include/maix_protocol.hpp` |

### 12.4 构建、运行与发布

常用最小例程：

- `examples/camera_display/`
- `examples/multi_threads/`
- `examples/peripheral_pinmap/`
- `examples/peripheral_uart/`
- `examples/vision_opencv_demo/`

增删源码后重新生成构建；只有文件集合未变化时才使用快速不重新生成路径。运行前确认 Launcher 或其它应用已经释放相机和屏幕。

MaixCAM Pro 仍使用 `maixcam` 发布平台，例如：

```text
maixcdk release -P maixcam
```

精确参数以当前 CLI `--help` 为准。交付时检查可执行文件架构、权限、`build/dl_lib` 动态依赖、模型和配置；不能只复制单个 ELF 到设备后碰运气。

内存检查参考：

- `docs/doc_zh/convention/memcheck.md`
- [内存检查](https://wiki.sipeed.com/maixcdk/doc/zh/convention/memcheck.html)

主机或 Valgrind 结果不能替代 Pro 上相机连续内存、长期运行和资源退出测试。

## 13. 性能与版本结论的正确引用

### 13.1 官方性能表的用途

MaixPy `README_ZH.md` 提供若干模型和传统/OpenCV 算法的官方性能表。它们用于估算能力级别和选择初始方案，不是项目验收结果。

引用官方数字时同时写明官方表中的：

- 设备；
- 测试日期或提交；
- 输入尺寸和格式；
- 是否只含推理；
- 是否包含 Python 前后处理；
- 是否启用双缓冲。

然后单独给出自己应用的真实条件和结果。禁止从官方单算子或纯推理 FPS 推导完整相机、视觉、显示、UART 和控制闭环 FPS。

### 13.2 自己的分段指标

至少分开：

```text
read
convert_or_copy
resize_or_preprocess
traditional_vision_or_npu
postprocess
association_or_tracking
control_and_uart
draw
show
total_wall
source_frame_age
```

报告调用次数、平均、P50、P95、P99 和最大值，并同时记录输入、候选数、漏检、重捕、显示状态和 MaixVision 状态。

### 13.3 必须按版本复核的内容

- 相机传感器模式和 FPS 档位；
- 构造函数签名、默认参数和枚举；
- 内置模型名称与 `/root/models` 内容；
- YOLO 类、输出节点和 Ultralytics 版本；
- 二维码硬件加速和各 NN 类最低 MaixPy 版本；
- OpenCV 是否包含某个 contrib 模块；
- MaixPy Release 与 MaixCDK 提交映射；
- `maixtool`、`maixcdk` 的命令参数和包格式；
- Pro 系统镜像、Pinmap 和外设行为。

## 14. MaixCAM Pro 官方资料核对清单

- [ ] 设备确认为 MaixCAM Pro，系统镜像文件明确属于 Pro。
- [ ] 已记录系统、MaixPy、MaixCDK、相机、镜头和模型哈希。
- [ ] 相机宽、高、格式和 FPS 已回读并以墙钟测量。
- [ ] 曝光、增益、白平衡、焦点和缓冲数有记录。
- [ ] 相机吞吐、视觉吞吐、显示率、控制率和帧龄没有混写。
- [ ] 正式性能测试记录 MaixVision 预览和 LCD 状态。
- [ ] Image/OpenCV 转换的每次复制和借用生命周期已审计。
- [ ] NPU 模型为 `.mud` + `.cvimodel`，预处理、标签和输出节点匹配。
- [ ] `dual_buff` 输出已与源帧配对，或明确关闭。
- [ ] 跟踪状态区分测量、预测、保持和丢失。
- [ ] Pinmap、3.3 V、共地、TX/RX 和上电默认状态已经复核。
- [ ] UART 协议处理部分读写、坏帧、重启和超时。
- [ ] 两端都有失联停止，GPIO 不直接驱动大功率负载。
- [ ] 应用入口、退出、自启、异常恢复和回退在 Pro 真机验证。
- [ ] C++ 使用 `maixcam` 平台和匹配 MaixPy Release 的 MaixCDK 提交。
- [ ] 公开包不含个人路径、账号、设备标识、密钥、私人数据和未授权资产。

## 15. 结论

MaixCAM Pro 的正确开发路线是：从 Pro 硬件页和 Pro 对应快速开始固定设备身份，用 MaixPy 教程与 API 打通相机、图像、显示和算法，用 `.mud` 与 `.cvimodel` 建立模型契约，用 Pro Pinmap 和 3.3 V 电气边界连接外设，最后按 Maix 应用规范或 MaixCDK 的 `maixcam` 目标发布。

官方资料负责给出可追溯起点；项目结论仍要来自固定版本、目标 Pro 真机、分段测量、困难输入、故障注入和安全退出。只要设备身份、版本、模型、帧龄、协议和回退路径都清楚，资料更新就不会把工程重新带回猜测状态。
