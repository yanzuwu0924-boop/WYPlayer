# WYPlayer

Windows 本地视频播放器。统一工程入口为 `WYPlayer.pro`。点击“打开视频”、按 Ctrl+O 或把一个本地文件拖到窗口即可播放。首页可重新打开上次选择的视频，也可双击最近播放记录。单个文件播完后返回首页。

播放中可以直接换片。点击“最近播放”并选中文件，或把新文件拖到画面上。全屏时也可以拖入文件或按 Ctrl+O。取消选择后继续观看原视频。也可以用 `WYPlayer.exe "视频文件路径"` 启动播放。

右上角可切换白天和黑暗模式，播放器会记住主题。点击“播放设置”或按 Ctrl+, 可打开独立设置窗口。窗口支持输入本地路径、选择硬件解码和渲染后端、切换全速播放。解码和渲染选择框会同步为兼容组合。

| 硬件解码 | 渲染 | 解码帧到窗口的路径 |
| --- | --- | --- |
| D3D11VA | Direct3D 11 | 在解码设备上使用 VideoProcessorBlt，从解码纹理的数组切片直接输出到交换链后缓冲 |
| DXVA2 | Direct3D 9 | DXVA2 视频处理器按片源的颜色矩阵和范围，将解码表面转换后写入窗口交换链 |
| CUDA | OpenGL | 将显存中的 Y、UV 平面按各自的行跨度复制到 CUDA 注册的 OpenGL 纹理，在片元着色器中转换为 RGB |
| D3D12VA | Direct3D 12 | 在同一 D3D12 设备上，直接将解码纹理的 Y、UV 平面作为着色器输入，转换为 RGB 并写入交换链后缓冲 |

四条路径的解码像素都留在 GPU 上。CUDA 路径包含显存内复制。D3D12 路径直接采样 NV12/P010 解码纹理，使用 GPU Fence 等待解码完成，并用三组帧资源保留在途 AVFrame 引用，直到渲染结束后才允许纹理回收。解码纹理启用并行读取，解码参考帧读取与着色器读取可以重叠。默认按原速播放 SDR 视频，FFmpeg 解码默认音轨并转换为立体声 PCM，SDL2 输出到系统默认播放设备。音量滑块可调至零以静音。没有音轨的视频也可正常播放。

SDR 播放支持常见的 8-bit NV12 和 10-bit P010 输入。设置窗口的“当前视频”显示分辨率、输入位深、播放采用的颜色矩阵和范围。播放器优先使用帧上的标记，缺失时读取解码器和视频轨道的信息。仍无标记时默认有限范围，并按画面高度选择 BT.601（576 行及以下）或 BT.709。当前呈现目标为普通 SDR 窗口。

勾选“全速播放”可关闭声音并测试视频吞吐量，每帧解码后立即渲染。取消勾选后，按控制栏所选倍速恢复有声播放。点击倍速按钮可选择 0.5x、0.75x、1.0x、1.25x、1.5x、2.0x，音频使用 FFmpeg atempo 保持音高。设置窗口的“当前视频”每半秒更新实时帧率和文件读取速度。读取速度按音频和视频两路实际读取的字节合计，包含系统文件缓存命中的数据。

点击“暂停”或按空格可暂停、继续。暂停时拖动进度条可以查看目标画面，继续后声音和画面从新位置播放。点击“全屏”、双击画面或按 F11 可以切换全屏，Esc 退出。全屏时，移动鼠标可唤出控制栏，静止 1 秒后控制栏和鼠标指针一起隐藏。控制栏浮在画面底部，显隐时视频尺寸保持不变。移出播放器或切换窗口也会收起控制栏；拖动进度或音量时保持显示。全屏控制栏的“设置”按钮可直接打开设置窗口。

进度条显示当前播放时间和总时长。对于可定位的本地视频，可以点击跳转，也可以按住滑块预览目标时间，松开后从该处继续播放。播放器会记住上次打开的视频路径，下次启动时自动填入。“打开视频”会从对应目录继续选片。

## 编译与运行

主窗口用 QWindowKit 将播放工具栏作为标题栏。可拖动标题栏空白区域移动窗口，双击最大化或还原，拖动边角调整大小。在 Windows 11 上悬停最大化按钮可打开系统贴靠布局。

工程内的 `third_party/qwindowkit` 随附 Qt 6.9.0 / MSVC 2022 x64 的 Debug 和 Release 动态库、头文件、qmake 配置及 Apache-2.0 许可证。qmake 会按配置链接 Core 和 Widgets，并把对应 DLL 和许可证复制到播放器旁。更换 Qt 版本或编译器时，应使用匹配的套件重新编译该依赖。当前采用上游 1.5.1.0，构建时启用 Widgets、关闭 Quick，并设置 `QWINDOWKIT_ENABLE_WINDOWS_SYSTEM_BORDERS=OFF`。[QWindowKit 对应源码](https://github.com/stdware/qwindowkit/tree/a5728ca73d3b0d25a622e6f96130a8ec9ac3a875)

1. 使用 Qt 6.9.0、Visual Studio 2022 x64、Windows SDK、FFmpeg 7.1.5 和 CUDA Toolkit 12.6。D3D12 模式需要显卡驱动支持对应编码及位深的 D3D12 视频解码，当前 FFmpeg 实现要求 Decode Tier 2 或更高。
2. 仓库随附 `third_party/ffmpeg-7.1/` 开发包，包含头文件、链接库、运行时和许可证，也可用 `FFMPEG_DIR` 指定其他安装位置。本项目使用 BtbN 的 Windows x64 LGPL shared 构建，原始压缩包 SHA-256 为 `0f376f96fb38554ccefb1b2ae9c7c6a7b351f0e60a372b38262c320e8392c5d0`。[对应上游开发包](https://github.com/BtbN/FFmpeg-Builds/releases/download/autobuild-2026-07-31-14-10/ffmpeg-n7.1.5-12-g1fdbca85aa-win64-lgpl-shared-7.1.zip)
3. `CUDA_PATH` 指向 CUDA Toolkit 安装目录。`SDL_DIR` 指向 SDL2 MSVC 开发包，默认为 `C:/codeRes/sdl`。在 Qt Creator 打开 `WYPlayer.pro`，选择 MSVC 64 位套件。升级已有构建目录时重新运行 qmake 并重新构建项目。构建后会自动将 FFmpeg 和 SDL2 的 DLL 复制到播放器旁。
4. 单独部署时，在配置好 Qt 的开发者命令行中对可执行文件运行 `windeployqt --release WYPlayer.exe`，并携带对应版本的 FFmpeg DLL。目标设备需要相应的显卡驱动，CUDA 模式要求当前 OpenGL 窗口使用支持 CUDA 互操作的 NVIDIA GPU。

## 源码

- `player/main.cpp` 启动应用，`player/playerWindow.cpp` 管理主窗口和播放会话。`player/videoScreen.cpp` 负责原生视频区域，`player/timelineSlider.cpp` 处理进度条交互。
- `player/playback.cpp` 在工作线程中打开媒体、选择硬件帧格式、解码、按时间戳呈现并在文件末尾排空解码器。
- `player/direct3d.cpp`、`player/d3d12Renderer.cpp` 和 `player/cudaGlRenderer.cpp` 管理每次播放所需的 GPU 资源。
