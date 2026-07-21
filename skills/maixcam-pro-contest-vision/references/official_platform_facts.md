# Sipeed 官方平台事实索引

实施前优先打开原始链接核对当前版本，不能把本文件当成永远不变的 API 头文件。

## 相机与格式

- 官方相机文档：<https://wiki.sipeed.com/maixpy/doc/zh/vision/camera.html>
- GC4653 常用官方档位包括 2560x1440@30、1280x720@60/80。高于 720p 的高帧率请求会回落；80 FPS 在部分设备可能出现纹路。
- 支持 `FMT_GRAYSCALE` 和 `FMT_YVU420SP`。尺寸使用偶数；在满足识别的前提下应降低处理分辨率。
- 缓冲数影响吞吐、内存和延迟，必须在具体程序中分别测量。

## OpenCV、显示与并行

- OpenCV：<https://wiki.sipeed.com/maixpy/doc/zh/vision/opencv.html>
- OpenCV 主要在 CPU 上运行。`image2cv/cv2image` 的复制和通道转换有成本；零拷贝需要严格管理生命周期和颜色顺序。
- 显示：<https://wiki.sipeed.com/maixpy/doc/zh/vision/display.html>
- `Display.show()` 在 MaixVision 连接时可能压缩并发送预览，正式基准应关闭预览。
- 官方显示线程示例：<https://github.com/sipeed/MaixPy/blob/main/examples/vision/display/display_multi_channel.py>
- NPU 双缓冲：<https://wiki.sipeed.com/maixpy/doc/zh/vision/dual_buff.html>。该结论适用于 CPU 与 NPU 流水，不可直接套用纯 OpenCV。

## C++、应用和启动

- MaixCDK：<https://wiki.sipeed.com/maixpy/doc/zh/source_code/maixcdk.html>
- 应用规范：<https://wiki.sipeed.com/maixcdk/doc/zh/convention/app.html>
- 应用安装：<https://wiki.sipeed.com/maixpy/doc/zh/basic/app.html>
- 开机自启：<https://wiki.sipeed.com/maixpy/doc/zh/basic/auto_start.html>
- 官方入口查找顺序为 `main.sh`、`main.py`、与 app id 同名的可执行文件。推荐通过设备设置选择已安装应用自启，避免底层启动脚本与 MaixVision 抢占相机或屏幕。
