# 教学工作流与提示词

这些提示词用于调用 Skill。把尖括号替换为项目事实；不要预填性能结论。

## 新项目架构

```text
使用 $maixcam-pro-contest-vision。阅读需求和 MaixCAM Pro 资料，先列出未知项、隐私边界、功能矩阵与证据矩阵。运行只读能力探测，核对官方资料和目标板版本。比较至少三类适用算法，给出选择门槛、失败模式、帧预算、状态机、板端 I/O 生命周期和真机验收。没有实测的数据留空并给测量步骤，不要编造。
```

## 旧代码完整迁移

```text
使用 $maixcam-pro-contest-vision 完整阅读附件旧代码、配置和测试。逐项列出输入、算法、状态、绘制、MaixCAM Pro GPIO/UART/PWM 使用、异常、校准和用户操作，制作功能保留矩阵。针对当前 MaixCAM Pro 运行库探测真实 API；不能直接移植的部分给出等价实现、证据和回归。先建立基线和帧预算再改代码，最终交付安装包、测试、性能定义、限制和回滚。
```

## FPS、延迟与帧龄

```text
使用 $maixcam-pro-contest-vision 分析代码和 timing CSV。区分相机配置 FPS、read FPS、vision FPS、display FPS、result/output Hz、吞吐、处理延迟和 frame age。拆分 read/convert/resize/vision/associate/result/board-output/draw/show/total，报告 P50/P95/P99/max、队列、丢帧和 source-frame lag。检查 buff_num、线程队列、MaixVision 预览和 NPU dual_buff 的源帧关联。只给有证据的数字。
```

## 算法比较

```text
使用 $maixcam-pro-contest-vision 为 <目标与场景> 做算法选型。量化最小像素、运动、遮挡、背景、光照、候选数量和延迟。比较颜色/连通域、灰度几何、模板/特征、标记、运动/光流、跟踪、NPU 与混合方案中适用者。为每项写输入格式、计算路径、失败模式、恢复、负样本和淘汰门槛。不要默认选择 YOLO。
```

## 移动目标不断锁

```text
使用 $maixcam-pro-contest-vision 设计移动目标管线。每帧执行便宜检测和关联，使用真实 dt 预测 ROI，绑定 source_frame_id 与时间戳，区分 MEASURED/PREDICTED/HOLD/LOST。加入同帧扩大 ROI、周期全局恢复、有限 HOLD 和过期结果丢弃。用快速反向、遮挡、出界、重新进入、多候选和相似干扰验证最长漏检、重捕、误锁、帧龄和输出新鲜度。
```

## MaixCAM Pro I/O 与资源安全

```text
使用 $maixcam-pro-contest-vision 审计 MaixCAM Pro 自身的 GPIO/UART/PWM 使用。先核对官方引脚图、3.3 V 电平、电源路径、反灌风险和 pinmap 占用；默认只做模块发现、UART 列举和现有映射查询。对每个输出定义所有者、初始非活动值、启用条件、超时、异常收敛和幂等释放。只有人工确认测试引脚与未知电路断开后才做 TX 监听、3.3 V loopback、GPIO 翻转或 PWM 非活动测试；检查短写、部分读取、资源冲突、重复打开、关闭异常与重启后的默认状态。
```

## 模型训练与转换

```text
使用 $maixcam-pro-contest-vision 审计 <模型> 到 MaixCAM Pro 的部署。固定训练代码、数据集许可、类别顺序、输入尺寸、颜色、mean/scale、ONNX 输出节点、转换工具和校准集。探测目标板对应 nn 类和模型格式；比较 INT8 与必要的 BF16，验证 ONNX 和 cvimodel 输出语义。记录 mud、模型和包的 SHA256，并测 NPU、CPU 前后处理、内存和 frame age。
```

## 应用打包

```text
使用 $maixcam-pro-contest-vision 按官方 APP 规范检查项目。结构化解析 app.yaml，确认 id、语义版本、files 白名单和唯一有效入口；按当前工具执行 release，检查 ZIP 路径、架构、权限、模型引用和 hash。给出本地安装、设置自启、冷启动、退出、卸载和回滚测试，不修改底层启动脚本除非有明确理由。
```

## 公开教学发布

```text
使用 $maixcam-pro-contest-vision 将项目整理为同学可复现的公开教材。把官方事实、源码事实、主机结果、真机结果、标定和假设分层；所有 API 带平台与版本条件。删除本机路径、历史对话、任务 ID、账号、网络和设备标识、密钥、人物信息和未授权素材。保留来源与许可证，清理后重建、扫描、计算 SHA256，并提供从能力探测到真机验收的复现流程。
```

## 代码审查清单

```text
使用 $maixcam-pro-contest-vision 做风险优先代码审查。重点检查：功能丢失；错误 API 假设；格式、颜色和复制；缓冲陈旧；NPU 源帧错配；预测冒充测量；无界队列；坐标和单位；UART 短写和部分读取；pinmap 冲突；GPIO/PWM 初始值；异常释放与退出；性能指标误定义；缺少真机和负样本测试。findings 按严重度给文件和行号，摘要放最后。
```

## 学习成果验收

学习者应能：

- 解释为什么配置 FPS 不等于视觉 FPS，处理延迟不等于帧龄；
- 从场景结构选择算法，而不是只会调用模型；
- 识别 RGB/BGR、YVU420SP、复制和借用内存风险；
- 为移动目标实现测量、预测、恢复和丢失状态；
- 设计带所有权、初始非活动值、有效期和幂等释放的 MaixCAM Pro 板端输出；
- 区分主机、板端和标定证据；
- 构建可回滚、可复现、无隐私泄露的应用包。

## 教学诚实性

示例性能必须附原始记录和环境。删去真实姓名、设备 ID 和私有路径后，仍要保留失败现象、限制和未完成项。公开教材的目标是传授可复现方法，不是展示无法验证的最佳数字。
