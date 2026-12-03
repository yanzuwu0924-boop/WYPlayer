# 原生硬解后端的音视频生产消费线程验证

在 Qt 6.9 / MSVC 2022 x64 环境中，先构建 WYPlayer.pro。进入 build，执行 qmake ../threadTests.pro -o Makefile.tests，再执行 nmake /f Makefile.tests.Release。Qt、FFmpeg、SDL2、QWindowKit 运行库应可从测试程序目录或 PATH 找到。

准备样片（需要带 libx264／libx265 的 FFmpeg）：

```bat
ffmpeg -y -f lavfi -i testsrc2=size=320x180:rate=30:duration=60 -f lavfi -i sine=frequency=440:sample_rate=48000:duration=62 -c:v libx265 -preset ultrafast -pix_fmt yuv420p10le -c:a pcm_s16le thread-control.mkv
ffmpeg -y -f lavfi -i testsrc2=size=320x180:rate=30:duration=4 -c:v libx264 -preset ultrafast -pix_fmt yuv420p thread-eight.mp4
ffmpeg -y -f lavfi -i testsrc2=size=320x180:rate=30:duration=4 -c:v libx265 -preset ultrafast -pix_fmt yuv420p10le thread-ten.mp4
release\threadTests.exe
release\threadTests.exe thread-control.mkv --backend 0
release\threadTests.exe thread-control.mkv --backend 1
release\threadTests.exe thread-control.mkv --backend 2
release\threadTests.exe "NAS SDR 视频完整路径" --nas --backend 3
```

控制样片要足够长，以免全速切换测试中自然到达 EOF。其音频比视频长两秒，用于验证视频帧排空后音频继续播放。传入 NAS 文件时，该文件替代控制测试中的视频；本地音频独立测试和 EOF 样片仍需存在。

--backend 依次为 0=D3D11VA、1=DXVA2、2=CUDA、3=D3D12VA，默认 3。四种后端运行相同测试；对本地样片和每个 NAS 文件分别运行四次。

测试验证音频生产自主推进、暂停时钟冻结、最新连续跳转、倍速时钟、暂停后读取停止、100 次视频跳转、暂停预览、倍速、全速恢复、拖动、窗口／全屏切换、队列满时停止、启动期间停止，以及 8／10-bit 文件各 120 帧完整呈现和音频尾部排空。测试静音运行，不替代实际听音检查，也不把不同输入上的速度差异当作线程架构收益。

播放统计浮层的 UI 验证工程为 uiTests.pro。在同一 build 目录执行 qmake ../uiTests.pro -o Makefile.ui、nmake /f Makefile.ui.Release，再运行 release\uiTests.exe。使用独立的 build/ui-test-settings 配置，不修改正常播放器设置。需要上述 thread-control.mkv。

UI 验证覆盖四种后端的浮层数据刷新、半透明背景、原生鼠标穿透、窗口移动、开关即时生效、全屏静止显示、最小化／恢复、停止隐藏及配置恢复，并生成深浅色下拉框和视频浮层截图供检查。
