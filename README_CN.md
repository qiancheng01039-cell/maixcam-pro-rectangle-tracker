# MaixCAM Pro 远距离矩形跟踪 v1.4.0

> 中文最终交付入口：零基础读者先阅读 [安装与机身启动](00_交付说明_安装与机身启动.md)，
> 再阅读 [完整架构与功能说明](01_视觉系统完整架构与功能说明.md)。MaixCAM Pro 高效开发方法、
> 提示词和 Skill 使用见 [开发指南](02_MaixCAM_Pro高效视觉开发指南与提示词.md)。
> 已验证运行包与中文详注源码的对应关系见 [来源说明](SOURCE_PROVENANCE.md)。

这是 MaixCAM Pro 原生 C++ 版本，保留矩形检测、预测 ROI、同帧全局恢复、
目标保持、云台控制、UART1 通信、看门狗和机身屏幕显示。

本版目标从“追求 60 FPS”调整为“约 50 FPS，优先提高 2 米小目标召回和移动连续性”。
实机帧率仍以 `[PERF] fps=` 为准，不能用相机驱动的 `readback=60` 代替。

## 1. v1.4.0 的关键变化

- 相机采集仍为 `320x192 GRAYSCALE @ 60 FPS`，每帧保留 `160x96` 全局搜索。
- 已锁定目标优先在原始 `320x192` 的预测小 ROI 内检测；视频中的同一 LOST 帧在
  `160x96` 只剩碎裂轮廓，而原图能形成完整四边形。
- 低清全局只要命中一次，就用下一帧原图小 ROI 做第二次确认，减少远距首次获取断续。
- 无锁时每 8 帧补一次原图小目标搜索；发现候选后紧接下一帧复核，不再等待下一个周期。
- 原图全局候选必须连续两帧确认，且先在全部候选中关联旧目标，不能由单帧大干扰物接管。
- 低清候选是否出现不再阻塞原图确认，修复远距离候选断续时的恢复饥饿。
- 云台短时漏检预测延长到 160 ms；超过后立即 LOST/停车，但视觉内部重捕锚点保留 500 ms。
  第 501 ms 起旧锚点先失效，目标必须重新经过两次全局确认。
- 原图 ROI 限制在最多 `160x96` 个像素，近距离 ROI 太大时自动退回低清路径，控制算力。
- 检测使用未经显示 LUT 修改的原始灰度；白位 245 和对比度 LUT 只在显示线程执行。
- 最小矩形面积从 80 降到 40，最小短边从 6 降到 4。
- 保留 `Canny 35/150 + Gaussian3 + 轮廓 + 四边形/直角验证`。
- 首次全局候选必须连续两帧关联成功，降低远距离噪声误锁风险。
- 已锁定目标的严格四边形检测失败时，仅在预测 ROI 内启用低阈值 Canny、3x3 闭合、
  四角支撑校验的 `minAreaRect` 弱边缘恢复。
- 原图全局小目标恢复额外要求四边形、直角和 0.80 填充率，拒绝像素化圆形/椭圆。
- ROI 保持 `scale=2.0`、最小边距增至 16 像素；预测外推最多使用最近 100 ms 速度。
- ROI 第一次失败仍在同一帧执行全局 Canny/轮廓恢复，不用预测值冒充测量值。
- 视觉 HOLD 与控制预测统一为 160 ms；原图恢复从漏检 120 ms 起提前介入。
- 120 ms 原图恢复按锁定时间直接触发，不再受 8 帧周期相位延迟；原图无候选时同帧继续低清恢复。
- 500 ms 锚点过期会同时清除原图待确认状态，过期目标必须重新连续确认两帧。
- 屏幕约每 4 个视觉帧更新一次，视觉和 UART 控制仍逐帧运行。
- `[PERF]` 拆分 `roi_ok`、`roi_fb`、`low_g`、`native_g`、HOLD/LOST 和最长连续漏检。
- 修正固定 MaixCDK 的显示错误码丢失和 UART 正错误码/字节数碰撞问题。

云台最终参数：Yaw 最大 15 RPM、Pitch 最大 12 RPM、软件速度斜率 240 RPM/s；
任意非零电机命令至少 2 RPM。动态死区缩为 6/3/1，中小误差 Kp 提高，速度上限表扩为
15/12/9/6/3，运动前馈由 0.04 提至 0.08。EMA 时间常数由 28 ms 降至 12 ms，
预测时间由 67 ms 增至 90 ms。UART1 帧格式、A18/A19 引脚和看门狗保持不变。

主机回归覆盖 128 个远距离正样本：4 种小尺寸、2 档对比度、16 种像素相位，
结果为 128/128；还覆盖弱对比 ROI 恢复、每帧 6-9 检测像素移动、突然反向、
圆形/三角形/椭圆拒绝、跨画面候选跳变拒绝、HOLD/LOST、控制协议和 UART 故障分类。
v1.4.0 另覆盖 `12x7` 原图小目标、低清候选阻塞恢复、多候选关联、200 帧弱边缘移动、
6 种小椭圆拒绝、160 ms 停控、500 ms 重捕以及最终云台斜率/最低转速边界。

## 2. 最终文件和哈希

源码仓库中的直接运行目录：

```text
dist/rectangle_tracker_cpp_release/
```

完整交付包解压后的直接运行目录：

```text
release/rectangle_tracker_cpp_release/
```

Maix 应用安装包在源码仓库中位于 `dist/`，在完整交付包中位于 `release/`：

```text
rectangle_tracker_cpp_v1.4.0.zip
SHA-256: 40c4ae5a3eb81d5e4559f92c2a8068df6d5a503e46f8c421b1650f7f3ec2633f
```

主程序在上述直接运行目录内：

```text
rectangle_tracker_cpp
SHA-256: 6e54723a507ff5a6848bcf5f566f29b8acce28ddc94ab05aad2870ead6af3035
```

## 3. 第一次真机运行

先让小车断开动力，或把车轮架空。电脑和 MaixCAM Pro 必须在同一网络。

先在 Windows PowerShell 进入完整交付包的解压根目录，然后执行：

```powershell
$releaseDir = (Resolve-Path ".\release\rectangle_tracker_cpp_release").Path
```

如果当前位于源码仓库根目录，则改用：

```powershell
$releaseDir = (Resolve-Path ".\dist\rectangle_tracker_cpp_release").Path
```

下面使用独立目录，不覆盖同学调云台时使用的 `/root/rectangle_tracker_cpp_v130_rc1`
回退版。IP 不要加 `< >`。先创建目标目录，再上传目录内容；重复执行也不会多嵌套一层目录：

```powershell
ssh root@10.84.181.98 "mkdir -p /root/rectangle_tracker_cpp_v140_rc1"
scp -r "$releaseDir\." root@10.84.181.98:/root/rectangle_tracker_cpp_v140_rc1/
```

输入设备密码后登录：

```powershell
ssh root@10.84.181.98
```

看到设备提示符 `#` 后，再逐行执行下面这些 Linux 命令：

```bash
killall launcher_daemon 2>/dev/null
cd /root/rectangle_tracker_cpp_v140_rc1
chmod +x rectangle_tracker_cpp
export LD_LIBRARY_PATH="$PWD/dl_lib:${LD_LIBRARY_PATH:-}"
./rectangle_tracker_cpp
```

不要在 Windows PowerShell 里直接执行 `killall`、`chmod`、`export`；这些命令只在 SSH
进入设备、看到 `#` 后执行。按 `Ctrl+C` 或机身 OK 键正常退出，不要使用 `kill -9`。

## 4. 一次验收怎么做

连续运行，不要中途暂停画面：

1. 无目标 10 秒，确认没有误锁，云台为 STOP/LOST。
2. 目标在 0.5-1 米静止 10 秒，确认进入 TRACK。
3. 目标放到约 2 米静止 15 秒，再连续横向、纵向移动 15 秒。
4. 快速遮挡约 100 ms 后移回，确认最多短暂 PREDICT/HOLD，然后恢复 TRACK。
5. 按 `Ctrl+C` 退出，确认资源正常释放。

必须同时检查：

```text
[PERF] fps=... detect_ok=... miss_max=... roi_ok=... roi_fb=使用/尝试 low_g=... native_g=...
[LINK] READY=1 ... TXE=0 SHORT=0 UNKNOWN=0
```

判断原则：

- 实测 `fps` 长时间接近或高于 50，才算达到本版性能目标。
- 移动阶段 `detect_ok` 应保持较高，不能长期进入 LOST。
- 远距离时 `roi_fb` 的使用次数增加是正常的，说明小轮廓恢复在维持已有目标。
- `read_fail`、`TXE`、`SHORT`、`UNKNOWN` 必须保持 0。
- 首次出现远距离目标会等待两次关联确认；低清连续命中通常增加 20-40 ms。
  仅靠原图恢复时，最坏先等待 8 帧搜索周期，再用下一帧确认。

## 5. UART1 接线

| MaixCAM Pro | 小车主控 |
| --- | --- |
| A19 / UART1_TX | RX |
| A18 / UART1_RX | TX |
| GND | GND |

只允许 3.3V TTL。A16/A17 是 UART0，留给 Maix Comm Protocol，不要与小车通信混用。

## 6. 关于 2 米距离

本版改善的是“2 米目标能否被识别和保持”。当前控制代码的距离估计上限仍为 1500 mm，
所以 2 米目标即使识别成功，日志中的 `D=` 和激光纵向补偿仍会钳在 1500 mm。

要让云台/激光在 2 米处物理落点准确，必须现场重新测量目标面积和激光 Y 偏移，再修改：

```text
kReferenceAreaPixels
kReferenceDistanceMm
kMaximumDistanceMm
kLaserYAtMaximumDistance
```

没有标定数据前不要直接把上限改成 2000 或 2500，这会让显示距离看似正确，但实际落点错误。

## 7. 重新构建

构建固定使用 MaixCDK 提交：

```text
2a0502ecb20e5695b28580b3689492b7a228f9e4
```

在 Linux/WSL 或官方 Docker 环境中设置 `MAIXCDK_PATH`。如果使用完整交付包，先进入
`source`；如果已经位于源码仓库根目录，不需要执行这条 `cd`：

```bash
cd source
```

然后执行：

```bash
bash scripts/build_release.sh
```

脚本会执行干净构建、校验/应用 MaixCDK 兼容补丁、使用 `Release -O3` 编译、生成 ZIP，
并更新 `release_info` 的真实 SHA-256 和文件大小。若只做已知干净目录的增量开发构建：

```bash
CLEAN_BUILD=0 bash scripts/build_release.sh
```

主机算法回归：

```bash
bash tests/run_host_tests.sh
```
