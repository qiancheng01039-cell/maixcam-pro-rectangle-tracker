# 基准测试与验收

## 指标字典

在测试前固定定义：

- `configured_camera_fps`: 请求或 API 返回的配置；
- `read_fps`: 成功获得应用帧的频率；
- `vision_fps`: 产生新视觉测量的频率；
- `display_fps`: 实际显示或预览频率；
- `control_hz`: 控制更新频率；
- `throughput_fps`: 长时间处理帧数除以墙钟时间；
- `processing_latency_ms`: read 返回到算法或控制输出的时间；
- `frame_age_ms`: 控制时刻到源帧采集参考时刻的年龄；
- `source_frame_lag`: 当前消费帧 ID 减结果源帧 ID；
- `miss_run`: 连续没有新测量的帧数和时间；
- `reacquisition_ms`: 目标重新可见到可信新测量的时间；
- `false_lock`: 锁定到非目标并超过规定确认时间；
- `output_quiesce_latency_ms`: 故障发生到 MaixCAM Pro 停止新输出并完成已配置非活动值写入的时间。

不能用其中一个名称替代另一个。

## 结构化 timing CSV

每行代表一个消费帧或循环。推荐字段：

```text
frame_id,timestamp_ms,result_source_frame_id,result_state,detected,
read_ms,convert_ms,resize_ms,vision_ms,associate_ms,control_ms,
uart_ms,draw_ms,show_ms,total_ms,frame_age_ms,queue_depth,dropped_frames
```

也可提供 `loop_start_ms/loop_end_ms` 或 `capture_ts_ms/control_ts_ms`，汇总脚本会推导相应指标。所有 `*_ms` 是毫秒数值，布尔值使用 `0/1` 或 `true/false`。错误行单独保留 `error` 字段，不静默丢弃。

运行：

```bash
python3 scripts/summarize_timing_csv.py timing.csv --json timing_summary.json
```

## 基准条件

记录：MaixCAM Pro 硬件版本、传感器、镜头、系统/运行库、SDK、模型 hash、输入格式和尺寸、FPS 档位、buff_num、曝光/增益/AWB、线程、预览、显示、日志等级、供电、环境光、温度或暖机时间。

正式测试前暖机，丢弃初始化帧和模型流水启动帧。使用足够长样本覆盖周期恢复和热状态；报告样本数和测试时长。

## 分层测试

1. **静态与主机单元测试**：数学、序列化、状态机、坐标、异常和打包。
2. **录制回放**：算法准确率、漏检段、恢复和参数回归；不声称板端性能。
3. **板端视觉测试**：在 MaixCAM Pro 上验证相机、算法、内存、耗时和帧龄，板端输出保持未启用。
4. **板端 I/O 测试**：验证 pinmap、GPIO 输入、UART 列举与有限 loopback、PWM 非活动配置以及错误释放；测试引脚不连接未知电路。
5. **视觉与板端输出联合测试**：只测 MaixCAM Pro 内部状态到 GPIO/UART/PWM 更新的语义、时序和失效收敛。
6. **耐久测试**：长时间内存、热、日志、I/O 重开、重启、自启和错误恢复。

每层保留独立证据标签。

## 场景矩阵

| 维度 | 最少覆盖 |
| --- | --- |
| 距离/尺寸 | 近、中、远、最小目标像素边界 |
| 位置 | 中心、四角、半出界、快速穿越边界 |
| 运动 | 静止、慢、快、加速、突然反向、相机抖动 |
| 可见性 | 清晰、模糊、短遮挡、长遮挡、重新进入 |
| 光照 | 正常、偏暗、过亮、阴影、反光、色温变化、频闪 |
| 候选 | 单目标、多目标、交叉、相似目标、身份交换 |
| 负样本 | 同色、同形、圆形/矩形干扰、屏幕图案、空场景 |
| 系统 | 预览开/关、显示开/关、日志档位、缓冲数 |
| 故障 | 空帧、worker 死亡、UART 打开/短写/部分读取失败、pinmap 冲突、GPIO 写失败、PWM 启动失败、关闭异常 |

## 准确率和连续性

检测任务报告 precision/recall 或清楚定义的 TP/FP/FN。定位任务报告中心、角点、角度或重投影误差分布。跟踪任务按时间序列报告最长漏检、重捕、误锁和身份切换，不只报告逐帧检测率。

预测框不计入“新测量成功”。可另外报告控制可用率，并按 `MEASURED/PREDICTED/HOLD/LOST` 分组。

## 性能统计

对每个阶段和总时间给出 count、mean、P50、P95、P99、max。报告超出帧预算的比例、实际 read/vision/control rate、queue depth、drop 数和 source-frame lag。

平均 FPS 会隐藏长尾；对低帧龄板端输出，验收条件优先约束 P95/P99 和最大允许陈旧时间。

## 内存与稳定性

启动后、暖机后、峰值路径、恢复路径和长时间运行分别记录 Linux 可用内存/RSS 与 CMM/ION 使用。检查：

- 每帧对象或图像泄漏；
- 模型重复加载；
- 无界队列或日志；
- 图像保存填满存储；
- 线程异常后资源未释放；
- 频繁分配导致抖动；
- 温升后的耗时变化。

耐久测试结束应能正常退出、重新启动相机和应用。

## 标定验收

相机内参至少记录分辨率、FPS 模式、镜头、焦点和重投影误差。坐标链使用已知点验证四角与中心。GPIO/UART/PWM 的输出值、更新时间和非活动状态分别用回读、loopback 或逻辑分析仪验证；不从函数成功返回推断物理引脚一定符合预期。

距离或成像尺度精度用独立标尺、标定板和重复实验验证，不从像素检测成功推断。

## 通过条件

在项目开始时把数值阈值写入项目自己的验收文档。禁止测试结束后为了通过而修改门槛；必须修改时记录理由和审批。

典型门槛类别：

- 功能保留项全部有测试；
- 指定场景 TP/FP/FN；
- P95/P99 总时间和帧龄；
- 最长漏检与重捕；
- 误锁和身份切换；
- 内存增长和耐久时长；
- 输出过期截止时间与 `output_quiesce_latency_ms`；
- 引脚资源释放、I/O 重开、重启、自启和回滚。

## 报告完整性

保留原始 CSV、日志、测试样本索引、脚本版本、配置、摘要 JSON 和失败案例。失败帧比成功截图更重要。没有完成的真机项目明确写“未验证”，不要用主机通过替代。
