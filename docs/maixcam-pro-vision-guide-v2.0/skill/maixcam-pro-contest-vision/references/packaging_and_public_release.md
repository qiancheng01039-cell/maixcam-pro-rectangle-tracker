# 应用打包与公开发布

## 官方 APP 结构

项目根目录至少包含 `app.yaml` 和入口。当前官方约定的启动查找顺序是：

```text
main.sh -> main.py -> 与 app id 同名的可执行文件
```

若多个入口同时存在，前面的会遮蔽后面的。公开包只保留有意使用的入口，或者解释为什么需要多个。

`app.yaml` 常用字段：

```yaml
id: example_vision
name: Example Vision
name[zh]: 视觉示例
version: 1.0.0
icon: assets/example.png
author: Example Authors
desc: Reproducible MaixCAM Pro vision application
desc[zh]: 可复现的 MaixCAM Pro 视觉应用
files:
  - main.py
  - assets
  - models
```

`id` 使用稳定的小写下划线名称，版本使用 `major.minor.patch`。优先使用 `files` 白名单，避免把日志、测试数据、源模型、`.git`、缓存和本机配置带入包。

## 打包命令

MaixPy：

```bash
maixtool release
maixtool deploy
```

MaixCDK：

```bash
maixcdk release -P maixcam
maixcdk deploy -P maixcam
```

这里的 `maixcam` 是 MaixCDK 当前用于 MaixCAM Pro 的工具目标名。若官方工具更改目标名，以固定版本的 `maixcdk --help` 和官方构建文档为准。

以当前官方文档和工具 `--help` 为准。固定工具版本并保存完整命令。`deploy` 适合局域网测试；最终交付使用 release 包和 hash。

## 包检查

运行：

```bash
python3 scripts/inspect_maix_app_package.py dist/example_vision_v1.0.0.zip
```

检查器只读 ZIP，使用 PyYAML 解析 `app.yaml`，报告：路径穿越、绝对路径、重复成员、大小、入口、app id、版本、白名单、可疑垃圾文件、ELF 类型、模型引用和每个文件 SHA256。

检查器不能证明程序可运行。还需在目标板验证架构、动态库、执行权限、模型加载、设备节点、相机释放和退出码。

## 安装与自启

按官方应用文档使用应用商店、`app_store_cli install`、`maixtool deploy` 或 `maixcdk deploy`。记录实际命令、设备运行库和安装结果。

优先在设备设置中选择已安装应用开机自启。不要在比赛前随意修改底层启动脚本；它可能与 launcher、MaixVision、相机或屏幕争用。验证：冷启动、无网络启动、相机失败、应用退出、重新进入 launcher 和取消自启。

## Release 内容

公开 release 至少包含：

- 可安装 APP ZIP；
- 源码或明确的源码 URL 与 commit；
- 配置示例，MaixCAM Pro GPIO/PWM/UART 主动输出默认关闭；
- 许可证和第三方 notices；
- 模型/数据集来源、许可证和 hash；
- `release_manifest.json`；
- `SHA256SUMS`；
- 已验证环境、测试摘要、限制和回滚版本。

不要把本机虚拟环境、编译缓存、完整训练集、私有权重、原始历史对话和未授权题目资料打包。

## 隐私与秘密扫描

清理后运行：

```bash
python3 scripts/scan_public_release.py PATH
```

人工复核以下内容：

- Windows/Linux/macOS 用户主目录和个人盘符路径；
- Codex thread/task ID、历史会话、内部提示和临时目录；
- API key、token、私钥、密码、WiFi SSID/密码；
- IP、MAC、设备序列号、hostname 和用户名；
- 学生姓名、学号、学校内部信息；
- 人脸、车牌、地理位置和图片 EXIF；
- 串口日志中的设备唯一信息；
- 专有模型、数据集、题目或厂商协议。

把路径替换为 `PROJECT_ROOT`、`<app_id>`、`/maixapp/apps/<app_id>` 等公共占位符。不要自动删除扫描命中；逐条判断并留下审核记录。

## 许可证

本 Skill 文档和 helper 采用 CC BY 4.0；下游项目可选择自己的兼容许可证，但必须保留本 Skill 的署名。

第三方代码、字体、模型、数据集、图像和题目材料各自遵循原许可证。CC BY 4.0 不能替你重新授权第三方内容。

发布扫描只检查许可证文件是否存在和常见隐私/秘密模式，不会自动判断许可证兼容性。人工建立依赖与素材清单，记录名称、版本、来源、SPDX 标识或原许可、修改、再分发条件和 hash；需要时生成 SBOM。二进制模型、图片 EXIF 和训练数据授权必须使用相应专用工具复核。

公开模型前记录：作者、来源 URL、原许可证、训练数据许可、模型格式、修改说明和 hash。来源不清时不要发布二进制权重。

## 可复现构建

保存：

- 源码 commit；
- SDK/toolchain/Python/依赖版本；
- 构建和 release 命令；
- `app.yaml`；
- 模型转换版本与参数；
- 输入产物和最终包 hash；
- 目标板 smoke test 记录。

公开说明不要依赖个人主目录或个人下载目录。使用相对路径和环境变量，并从干净目录重新构建一次。

## Hash 与签出顺序

1. 冻结源码和依赖；
2. 构建 release；
3. 检查应用包；
4. 执行隐私和许可证审计；
5. 删除或替换不应公开内容；
6. 从干净目录重建；
7. 再次检查；
8. 最后计算 SHA256 和填写 manifest。

任何修改都会让旧 hash 失效。不要先算 hash 再脱敏。

## 回滚

保留最后一个在同等硬件通过验收的 APP 包、配置、模型、SHA256 和安装说明。新版本没有完成真机等价验证前不覆盖已知可用版本。

回滚测试包括卸载或覆盖安装、配置兼容、数据目录迁移、自启选择，以及 MaixCAM Pro GPIO/PWM/UART 输出保持非活动的默认状态。
