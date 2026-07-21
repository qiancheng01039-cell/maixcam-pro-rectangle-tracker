# MaixCAM Pro 远距离矩形跟踪 v1.3.0

这是 MaixCAM Pro 原生 C++ 版本，保留矩形检测、预测 ROI、同帧全局恢复、
目标保持、云台控制、UART1 通信、看门狗和机身屏幕显示。

本版目标从“追求 60 FPS”调整为“约 50 FPS，优先提高 2 米小目标召回和移动连续性”。
实机帧率仍以 `[PERF] fps=` 为准，不能用相机驱动的 `readback=60` 代替。

## 1. v1.3.0 的关键变化

- 相机采集仍为 `320x192 GRAYSCALE @ 60 FPS`，每帧保留 `160x96` 全局搜索。
- 已锁定目标优先在原始 `320x192` 的预测小 ROI 内检测；视频中的同一 LOST 帧在
  `160x96` 只剩碎裂轮廓，而原图能形成完整四边形。
- 低清全局只要命中一次，就用下一帧原图小 ROI 做第二次确认，减少远距首次获取断续。
- 无锁时每 12 帧补一次原图全局恢复，并使用独立两次确认状态，不会被中间低清 miss 清空。
- 云台控制有效期仍为 120 ms；超过后立即 LOST/停车，但视觉内部重捕锚点保留 500 ms。
  第 501 ms 起旧锚点先失效，目标必须重新经过两次全局确认。
- 原图 ROI 限制在最多 `160x96` 个像素，近距离 ROI 太大时自动退回低清路径，控制算力。
- 检测使用未经显示 LUT 修改的原始灰度；白位 245 和对比度 LUT 只在显示线程执行。
- 最小矩形面积从 80 降到 40，最小短边从 6 降到 4。
- 保留 `Canny 35/150 + Gaussian3 + 轮廓 + 四边形/直角验证`。
- 首次全局候选必须连续两帧关联成功，降低远距离噪声误锁风险。
- 已锁定目标的严格四边形检测失败时，仅在预测 ROI 内启用带四角支撑校验的
  `minAreaRect` 小轮廓恢复。
- ROI 扩大到 `scale=2.0`、最小边距 12 像素，速度滤波系数降到 0.40。
- ROI 第一次失败仍在同一帧执行全局 Canny/轮廓恢复，不用预测值冒充测量值。
- 视觉 HOLD 与控制预测统一为 120 ms，超过时间立即停止，不长期发送旧目标命令。
- 屏幕约每 4 个视觉帧更新一次，视觉和 UART 控制仍逐帧运行。
- `[PERF]` 新增 `roi_fb=使用次数/尝试次数`，用于判断远距恢复是否生效。
- 修正固定 MaixCDK 的显示错误码丢失和 UART 正错误码/字节数碰撞问题。

主机回归覆盖 128 个远距离正样本：4 种小尺寸、2 档对比度、16 种像素相位，
结果为 128/128；还覆盖弱对比 ROI 恢复、每帧 6-9 检测像素移动、突然反向、
圆形/三角形/椭圆拒绝、跨画面候选跳变拒绝、HOLD/LOST、控制协议和 UART 故障分类。
v1.3.0 另覆盖同一张 `320x192` 原图经 `INTER_AREA` 缩小后丢失四边形、原图恢复成功，
以及 120 ms 停控、500 ms 重捕和过期边界重新确认。

## 2. 最终文件和哈希

直接运行目录：

```text
dist/rectangle_tracker_cpp_release/
```

Maix 应用安装包：

```text
dist/rectangle_tracker_cpp_v1.3.0.zip
SHA-256: 3cc0c08d54ff09c3aa384146bf88b41c4cc5a1ce912a44e5e1d85324a8e09b1a
```

主程序：

```text
dist/rectangle_tracker_cpp_release/rectangle_tracker_cpp
SHA-256: 0c63dc169fa338c98433cd454cff638ffeb5a497242443870ce4376e082c6b71
```

## 3. 第一次真机运行

先让小车断开动力，或把车轮架空。电脑和 MaixCAM Pro 必须在同一网络。

在 Windows PowerShell 执行下面一整条命令。IP 不要加 `< >`：

下面使用独立开发目录，不覆盖同学调云台时使用的
`/root/rectangle_tracker_cpp_v120_release` 稳定版。

```powershell
scp -r "C:\Users\Qiancheng\Documents\Codex\2026-07-18\miaxcam-pro\outputs\maixcam_pro_rectangle_cpp\dist\rectangle_tracker_cpp_release" root@10.84.181.98:/root/rectangle_tracker_cpp_v130_dev
```

输入设备密码后登录：

```powershell
ssh root@10.84.181.98
```

看到设备提示符 `#` 后，再逐行执行下面这些 Linux 命令：

```bash
killall launcher_daemon 2>/dev/null
cd /root/rectangle_tracker_cpp_v130_dev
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
[PERF] fps=... detect_ok=... roi=... roi_fb=使用/尝试 global=... read_fail=0
[LINK] READY=1 ... TXE=0 SHORT=0 UNKNOWN=0
```

判断原则：

- 实测 `fps` 长时间接近或高于 50，才算达到本版性能目标。
- 移动阶段 `detect_ok` 应保持较高，不能长期进入 LOST。
- 远距离时 `roi_fb` 的使用次数增加是正常的，说明小轮廓恢复在维持已有目标。
- `read_fail`、`TXE`、`SHORT`、`UNKNOWN` 必须保持 0。
- 首次出现远距离目标会等待两次关联确认；低清连续命中通常增加 20-40 ms，
  仅靠周期原图恢复时可能增加约 300 ms，不是漏检。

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

在 Linux/WSL 或官方 Docker 环境中设置 `MAIXCDK_PATH`，然后执行：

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
