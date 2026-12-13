# 软硬解后端的音视频生产消费线程验证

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
release\threadTests.exe thread-control.mkv --backend 4
release\threadTests.exe "NAS SDR 视频完整路径" --nas --backend 3
```

控制样片要足够长，以免全速切换测试中自然到达 EOF。其音频比视频长两秒，用于验证视频帧排空后音频继续播放。传入 NAS 文件时，该文件替代控制测试中的视频；本地音频独立测试和 EOF 样片仍需存在。

--backend 依次为 0=D3D11VA、1=DXVA2、2=CUDA、3=D3D12VA、4=软件解码＋专用 D3D11 渲染，默认 3。五种后端运行相同测试；可对本地样片和每个 NAS 文件分别运行。

测试验证音频生产自主推进、暂停时钟冻结、最新连续跳转、倍速时钟、暂停后读取停止、100 次视频跳转、暂停预览、倍速、全速恢复、拖动、窗口／全屏切换、队列满时停止、启动期间停止，以及 8／10-bit 文件各 120 帧完整呈现和音频尾部排空。测试静音运行，不替代实际听音检查，也不把不同输入上的速度差异当作线程架构收益。

播放统计浮层的 UI 验证工程为 uiTests.pro。在同一 build 目录执行 qmake ../uiTests.pro -o Makefile.ui、nmake /f Makefile.ui.Release，再运行 release\uiTests.exe。使用独立的 build/ui-test-settings 配置，不修改正常播放器设置。需要上述 thread-control.mkv。

UI 验证覆盖五种后端的浮层数据刷新、半透明背景、原生鼠标穿透、窗口移动、开关即时生效、全屏静止显示、最小化／恢复、停止隐藏及配置恢复，并生成深浅色下拉框和视频浮层截图供检查。

Qt 页面重构后的 UI 验证还检查首页/播放页的 QStackedWidget 层级、控制栏所属父页面、全屏期间父级不变、移动鼠标唤出控制栏、视频上方按钮的实际 Qt 鼠标命中、暂停时保持控制栏，以及控制栏显隐不改变视频尺寸。五种后端共 99 项检查通过。设置与续播、字幕选轨等分别继续使用下述回归工程。

软件帧的 GPU 色彩校验使用 softwareTests.pro：在 build 中执行 qmake ../softwareTests.pro -o Makefile.software、nmake /f Makefile.software.Release，再运行 release\softwareD3d11Tests.exe。该测试链接 swscale 仅生成 CPU 参考，播放器不使用 swscale 转换视频。通过桌面实际像素验证五种格式 × 两种范围 × 三种矩阵 × 正负行跨度的 60 组组合，交替使用奇数尺寸，并验证不支持的格式与 HDR 输入报错。测试窗口必须可见且无遮挡；当前本机每组与 CPU 参考的最大误差为 1 个 8-bit 色阶，测试容差为 2。

设置与续播验证使用 preferencesTests.pro：在 build 中执行 qmake ../preferencesTests.pro -o Makefile.preferences、nmake /f Makefile.preferences.Release，再运行 release\preferencesTests.exe。使用独立的 build/preferences-test-settings 配置和 thread-control.mkv，并创建 thread-resume-b.mkv 作为第二个视频。覆盖设置配对恢复、全速与倍速分别恢复、音量／比例／调试／路径、五秒定时保存、暂停预览、换片和关闭保存、独立视频断点、跨后端恢复、文件指纹失效及播完从头播放。还直接验证五种后端的首帧续播、暂停预览和打开期间用户跳转的优先级。

内封字幕验证使用 subtitleTests.pro；先在 build 中将上面的控制样片与两条文本轨封装在一起：

```bat
..\third_party\ffmpeg-7.1\bin\ffmpeg.exe -y -i thread-control.mkv -i ..\tests\fixtures\subtitle-a.srt -i ..\tests\fixtures\subtitle-b.ass -map 0:v -map 0:a -map 1 -map 2 -c copy -metadata:s:s:0 language=zho -metadata:s:s:0 title=Text -metadata:s:s:1 language=eng -metadata:s:s:1 title=ASS -disposition:s:0 default -disposition:s:1 0 subtitle-sample.mkv
qmake ..\subtitleTests.pro -o Makefile.subtitles
nmake /f Makefile.subtitles.Release
release\subtitleTests.exe
```

确保播放器构建已经将第三方 DLL 部署到 release，测试工程不运行重复部署命令。测试使用独立 subtitle-test-settings，不修改正常配置；截图按实际显示器的局部坐标截取，避免副屏黑图。覆盖独立字幕层在没有视频渲染器时工作、低帧率帧内字幕起止、暂停冻结、倍速/全速计时、跳转清空和包队列超限独立失败。再逐一验证五个视频后端的两条内封轨、默认选择、中文/ASS样式实际屏幕像素差、字幕关闭后的透明视频画面、暂停切轨、前后跳转、缓存长字幕回看、全屏/恢复和停止。最后验证播放器两个选轨入口同步、每文件选择及关闭状态记忆、重复打开和销毁。位图字幕、外挂字幕及首次跳到未读长字幕的完整恢复不属于已通过的范围。

以下可选样片用于补充验证 MOV_TEXT、WebVTT、非零媒体起始时间和字体附件。字体从本机 Windows 读取，仅生成 build 中的测试媒体，不随源码分发。测试程序发现这些文件时自动纳入验证：

```bat
..\third_party\ffmpeg-7.1\bin\ffmpeg.exe -y -i thread-control.mkv -i ..\tests\fixtures\subtitle-a.srt -map 0:v -map 1 -c:v copy -tag:v hvc1 -c:s mov_text -an subtitle-movtext.mp4
..\third_party\ffmpeg-7.1\bin\ffmpeg.exe -y -i subtitle-sample.mkv -map 0:v -map 0:s:0 -c:v copy -c:s webvtt subtitle-webvtt.mkv
..\third_party\ffmpeg-7.1\bin\ffmpeg.exe -y -i subtitle-sample.mkv -map 0:v -map 0:s -c copy -output_ts_offset 7 subtitle-origin.mkv
..\third_party\ffmpeg-7.1\bin\ffmpeg.exe -y -i subtitle-sample.mkv -map 0:v -map 0:s -c copy -attach C:\Windows\Fonts\arial.ttf -metadata:s:t:0 mimetype=application/x-truetype-font -metadata:s:t:0 filename=Arial.ttf subtitle-font.mkv
```

本机 Release 和 Debug 均完成 122 项字幕检查；Debug 还用于验证 Qt OpenGL 函数表在其上下文销毁前释放，异常关闭字幕和正常停止均不触发断言。
