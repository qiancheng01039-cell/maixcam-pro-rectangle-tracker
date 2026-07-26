# Sipeed 官方资料地图

本索引只服务 MaixCAM Pro，并于 2026-07-26 核对。链接、主分支文档和 API 会继续变化；实施时记录检索日期和上游提交，不要把本文件当作固定版本的头文件。部分官方 URL、模型库筛选值和工具目标名仍使用内部标识 `maixcam`，这里仅因 MaixCAM Pro 官方流程实际需要而保留。

## 证据优先级

1. 电气限制、接口和板级规格：硬件页、原理图、引脚图和芯片资料。
2. 已安装能力：目标板实际运行库、生成 API 文档和最小调用结果。
3. C++ 签名和行为：项目固定的 MaixCDK 头文件、源码和对应提交。
4. 教程：用于发现推荐流程和注意事项，但必须与目标版本复核。
5. 官方 examples：用于验证典型组合，不代表所有版本和场景都达到相同性能。
6. MaixHub、讨论区和社区文章：用于寻找模型和经验，不能单独支撑平台事实。

## 硬件与系统

| 主题 | 官方入口 | 使用时机 |
| --- | --- | --- |
| MaixCAM Pro 硬件 | <https://wiki.sipeed.com/hardware/zh/maixcam/maixcam_pro.html> | 核对 SG2002、内存、摄像头接口、IO 电平、引脚图和资料下载 |
| MaixCAM Pro 快捷入口 | <https://wiki.sipeed.com/maixcam-pro> | 查找硬件、软件生态和资料汇总入口 |
| MaixCAM Pro 快速开始（官方共用路径） | <https://wiki.sipeed.com/maixpy/doc/zh/README_MaixCAM.html> | 首次启动、运行库、终端、串口模块和开发入口；只读取 Pro 适用内容 |
| 系统升级 | <https://wiki.sipeed.com/maixpy/doc/zh/basic/upgrade.html> | 固定或升级 OS 与运行库前核对流程 |
| Linux 基础 | <https://wiki.sipeed.com/maixpy/doc/zh/basic/linux_basic.html> | SSH、文件、进程和系统排查 |
| MaixVision | <https://wiki.sipeed.com/maixpy/doc/zh/basic/maixvision.html> | IDE、运行、预览和打包 |
| 系统源码 | <https://github.com/sipeed/LicheeRV-Nano-Build> | 只有需要系统、驱动或内存布局修改时使用 |
| SG2002 资料入口 | <https://github.com/sophgo/sophgo-doc/releases> | 寄存器、芯片和底层能力；不等同 MaixPy API |

## MaixPy API 与源码

| 主题 | 官方入口 |
| --- | --- |
| MaixPy 文档主页 | <https://wiki.sipeed.com/maixpy/> |
| 生成 API 总索引 | <https://wiki.sipeed.com/maixpy/api/index.html> |
| Camera API | <https://wiki.sipeed.com/maixpy/api/maix/camera.html> |
| Image API | <https://wiki.sipeed.com/maixpy/api/maix/image.html> |
| Display API | <https://wiki.sipeed.com/maixpy/api/maix/display.html> |
| NN API | <https://wiki.sipeed.com/maixpy/api/maix/nn.html> |
| Tracker API | <https://wiki.sipeed.com/maixpy/api/maix/tracker.html> |
| Time API | <https://wiki.sipeed.com/maixpy/api/maix/time.html> |
| System API | <https://wiki.sipeed.com/maixpy/api/maix/sys.html> |
| Application API | <https://wiki.sipeed.com/maixpy/api/maix/app.html> |
| Thread API | <https://wiki.sipeed.com/maixpy/api/maix/thread.html> |
| Pipeline API | <https://wiki.sipeed.com/maixpy/api/maix/pipeline.html> |
| MaixPy 源码和 examples | <https://github.com/sipeed/MaixPy> |
| 查看源码教程 | <https://wiki.sipeed.com/maixpy/doc/zh/basic/view_src_code.html> |

## 相机、图像与显示

| 主题 | 官方入口 | 重点复核 |
| --- | --- | --- |
| 相机教程 | <https://wiki.sipeed.com/maixpy/doc/zh/vision/camera.html> | 传感器、档位、格式、曝光、AWB、缓冲、低延迟和 raw |
| 图像操作 | <https://wiki.sipeed.com/maixpy/doc/zh/vision/image_ops.html> | 格式、裁剪、缩放、变换、复制与字节转换 |
| OpenCV | <https://wiki.sipeed.com/maixpy/doc/zh/vision/opencv.html> | `image2cv`、`cv2image`、BGR/RGB、copy 与生命周期 |
| 显示 | <https://wiki.sipeed.com/maixpy/doc/zh/vision/display.html> | 屏幕与 MaixVision 自动压缩预览 |
| NPU 双缓冲 | <https://wiki.sipeed.com/maixpy/doc/zh/vision/dual_buff.html> | CPU/NPU 流水、上一帧结果和额外内存 |
| 内存 | <https://wiki.sipeed.com/maixpy/doc/zh/pro/memory.html> | 用户内存、CMM/ION/CMA 和图像/NPU 内存 |

## 传统视觉、标记与跟踪

| 主题 | 官方入口 |
| --- | --- |
| LAB 色块 | <https://wiki.sipeed.com/maixpy/doc/zh/vision/find_blobs.html> |
| 直线与巡线 | <https://wiki.sipeed.com/maixpy/doc/zh/vision/line_tracking.html> |
| AprilTag | <https://wiki.sipeed.com/maixpy/doc/zh/vision/apriltag.html> |
| QRCode | <https://wiki.sipeed.com/maixpy/doc/zh/vision/qrcode.html> |
| Barcode | <https://wiki.sipeed.com/maixpy/doc/zh/vision/find_barcodes.html> |
| ByteTrack 多目标跟踪 | <https://wiki.sipeed.com/maixpy/doc/zh/vision/object_track.html> |

对 `find_lines`、`find_line_segments`、`find_circles`、`find_rects`、`find_template`、`find_keypoints`、`find_displacement`、形态学和直方图等没有独立教程或教程较少的能力，直接核对 Image API、固定版本头文件和官方 examples。

## NPU、训练与模型部署

| 主题 | 官方入口 |
| --- | --- |
| AI 视觉总览 | <https://wiki.sipeed.com/maixpy/doc/zh/vision/ai.html> |
| YOLO 目标检测 | <https://wiki.sipeed.com/maixpy/doc/zh/vision/yolov5.html> |
| 自定义 YOLO、Pose、Seg、OBB | <https://wiki.sipeed.com/maixpy/doc/zh/vision/customize_model_yolo.html> |
| OBB | <https://wiki.sipeed.com/maixpy/doc/zh/vision/detect_obb.html> |
| 分割 | <https://wiki.sipeed.com/maixpy/doc/zh/vision/segmentation.html> |
| MaixHub 在线训练 | <https://wiki.sipeed.com/maixpy/doc/zh/vision/maixhub_train.html> |
| 部署路线选择 | <https://wiki.sipeed.com/maixpy/doc/zh/ai_model_converter/ai_model_deploy.html> |
| MaixCAM Pro ONNX 转换（官方路径标识为 maixcam） | <https://wiki.sipeed.com/maixpy/doc/zh/ai_model_converter/maixcam.html> |
| ONNX 导出与裁剪 | <https://wiki.sipeed.com/maixpy/doc/zh/ai_model_converter/onnx_export.html> |
| MaixCAM Pro 模型库（官方筛选值为 maixcam） | <https://maixhub.com/model/zoo?platform=maixcam> |

模型教程可能比板上运行库更新。先探测 `nn` 中的类，再核对 `.mud`、`.cvimodel`、输入格式、输出节点、mean、scale、标签顺序和量化校准集。

## MaixCAM Pro 板端 I/O 与资源

| 主题 | 官方入口 |
| --- | --- |
| Pinmap | <https://wiki.sipeed.com/maixpy/doc/zh/peripheral/pinmap.html> |
| UART | <https://wiki.sipeed.com/maixpy/doc/zh/peripheral/uart.html> |
| GPIO | <https://wiki.sipeed.com/maixpy/doc/zh/peripheral/gpio.html> |
| PWM | <https://wiki.sipeed.com/maixpy/doc/zh/peripheral/pwm.html> |
| I2C | <https://wiki.sipeed.com/maixpy/doc/zh/peripheral/i2c.html> |
| WDT | <https://wiki.sipeed.com/maixpy/doc/zh/peripheral/wdt.html> |
| Maix 通信协议 | <https://wiki.sipeed.com/maixpy/doc/zh/comm/maix_protocol.html> |
| 协议规范源码 | <https://github.com/sipeed/MaixCDK/blob/main/docs/doc_zh/convention/protocol.md> |

## C++、应用与发布

| 主题 | 官方入口 |
| --- | --- |
| MaixCDK 介绍 | <https://wiki.sipeed.com/maixpy/doc/zh/source_code/maixcdk.html> |
| MaixCDK 源码 | <https://github.com/sipeed/MaixCDK> |
| APP 规范 | <https://wiki.sipeed.com/maixcdk/doc/zh/convention/app.html> |
| 应用安装与打包 | <https://wiki.sipeed.com/maixpy/doc/zh/basic/app.html> |
| 开机自启 | <https://wiki.sipeed.com/maixpy/doc/zh/basic/auto_start.html> |

## 更新审计

每次正式项目开始时记录：官网页面更新时间、MaixPy/MaixCDK 提交、目标板版本、失效链接和发现的文档冲突。不要静默修改旧的测量结论；创建新记录并注明替代关系。
