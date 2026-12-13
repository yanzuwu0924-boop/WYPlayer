# NewWYPlayer

在 Qt Creator 中打开 `NewWYPlayer.pro`，选择 Desktop Qt 6.9.0 MSVC2022 64bit。

工程根目录的 `NewWYPlayer.pro` 包含两份模块清单，`main.cpp` 是程序入口。

- `ui/` 由 `ui/ui.pri` 管理，包含界面源码、`forms/` 中的 Qt Designer 表单、`resources/` 中的 SVG 图标和 QWindowKit 配置。
- `playerCore/` 由 `playerCore/playerCore.pri` 管理，包含播放调度、视频解码、三帧有界队列、视频帧适配、D3D11 和 D3D12 渲染、音频和字幕管线。

仓库内附 FFmpeg 7.1。需另行准备 SDL2 x64 开发包，默认目录为 `C:/codeRes/sdl`，可通过环境变量 `SDL_DIR` 指定，构建会复制运行时 DLL。

项目复用仓库根目录 `third_party/qwindowkit` 中的依赖。需要使用其他 Qt 套件时，可通过环境变量 `QWK_DIR` 指定匹配的 QWindowKit 安装目录。

启动进入首页。可点击“打开视频”、按 Ctrl+O、拖入一个本地文件、重新打开上次选择，或双击最近播放记录。播放页可按 Ctrl+O 换片，点击左上角的返回按钮回到首页。

首页和播放器各自拥有顶层窗口，并各自读取持久化偏好。应用级 `playbackSessionManager` 持有当前播放器和正在关闭的会话。返回首页或换片时隐藏旧窗口并停止界面交互，首页或新窗口可以立即显示。收到会话的 `shutdownReady` 后，管理器在 UI 线程销毁窗口，再从容器移除该会话。退出应用时，Qt 事件循环持续运行到容器清空。

在设置中单选播放方案后自动保存，下次打开视频时生效。DXVA2（默认）、D3D11VA、CUDA 和“软解 + D3D11”使用 Direct3D 11，D3D12VA 使用 Direct3D 12。以上五种方案通过 QRhiWidget 呈现。“软解 + QPainter”使用普通 QWidget 绘制，无需初始化 D3D 视频设备。项目使用 Qt 的 `gui-private` 头文件，构建和运行时应使用同一版本的 Qt。

点击“检测环境”后，播放器在独立进程中逐项解码内置的 640×384 SDR 样帧（H.264 8 位、HEVC 10 位、AV1 8 位、AV1 10 位），验证输出位深和离屏渲染的色块。悬停在未通过的结果上可查看原因。检测不更改当前选择，也不能保证其他编码、分辨率或帧率的片源均可播放。打开不支持的视频时，弹窗会显示文件名及失败原因。

启用 CUDA 需在运行 qmake 前将 `CUDA_PATH` 指向 NVIDIA CUDA Toolkit 安装目录。构建脚本检测 `include/cudaD3D11.h` 和 `lib/x64/cuda.lib`，缺少时禁用 CUDA 选项。运行时按需加载 NVIDIA 驱动，Qt 所用显卡须支持 CUDA、对应视频的硬解和 D3D11 互操作。

## Qt Designer 预览

打开 [playbackWindow.ui](ui/forms/playbackWindow.ui) 查看标题栏和播放区域的相对位置。打开 [playbackPageWidget.ui](ui/forms/playbackPageWidget.ui) 查看视频、播放信息、字幕和控制栏的叠放关系。可从对象查看器选中被遮挡的层。要编辑控制栏内部的按钮，打开 [playbackControlsWidget.ui](ui/forms/playbackControlsWidget.ui)。

Designer 将提升控件当作普通 QWidget，表单使用真实控件生成的静态预览显示黑色主题和示例内容。播放器运行时使用各控件和统一主题。修改子表单或主题后，用相同的 Qt 套件单独构建并运行 [designerPreview.pro](ui/designer/designerPreview.pro)，再重新打开父表单，即可更新预览图。预览工具不播放视频，也不读写播放记录。

## 视频呈现

- `videoSurfaceWidget` 根据会话只加载一份显示表单。`rhiVideoWidget` 在 Qt 图形设备就绪后创建渲染器并启动调度。`painterVideoWidget` 所在容器首次显示时直接启动调度。两者共用画面比例、字幕和控制栏布局。
- `videoDecoder` 把视频帧引用放入容量为 3 的 `videoFrameQueue`。调度线程按 PTS 和音频时钟取帧、同步、准备输入。全速模式跳过时钟等待，窗口可见时仍逐帧提交。
- D3D11VA 复用 Qt 设备，直接保留解码纹理切片。DXVA2 按 LUID 匹配同一显卡，在调度线程通过 D3D9 视频处理器写入共享 RGB 纹理。三张纹理轮换，D3D9 写完后才交付。重用前检查引用释放和 D3D11 读取完成事件。设备或格式不支持时报告错误。
- CUDA 按 Qt 的 DXGI 适配器选择解码设备。调度线程交付 CUDA 帧引用，D3D11 渲染器在 Qt 渲染回调中注册、映射纹理并复制 NV12 或 P010 平面，避免在其他线程与 Qt 送显并发调用驱动。三个纹理槽轮换，暂停重绘复用已上传的帧。复制在显存内完成，视频像素不回读系统内存。
- 两种软解方案均由 FFmpeg 自动选择线程数。“软解 + D3D11”支持 YUV420P、YUVJ420P、YUV420P10LE、NV12 和 P010LE。渲染回调中上传原始平面，和 CUDA 共用 GPU 转色和缩放着色器。暂停缩放时复用已上传的纹理。
- “软解 + QPainter”由调度线程用 libswscale 在转换 SDR 色彩的同时按视频区域的实际像素尺寸缩放，输出 RGB32 或 RGB30。界面通过 QImage 隐式共享图像，按像素一对一绘制。拉伸时先临时铺满上一帧，暂停时由调度线程从保留的一帧原始数据重新转换，不推进播放进度。环境检测同样验证转色、缩放及 QPainter 离屏绘制。
- D3D12VA 复用 Qt 的 D3D12 设备，图形队列等待解码栅栏后，着色器直接采样解码纹理的 Y 和 UV 平面。每个 Qt 在途帧槽独立保留描述符和解码帧，避免 GPU 读取期间被复用。
- `videoFrameExchange` 只允许一帧等待提交。定位时使旧代次失效，停止时解除等待。窗口最小化时保留最新画面，避免等待隐藏窗口提交而阻塞音频。
- `rhiVideoWidget::render()` 在 Qt 渲染回调中将画面写入 Qt 离屏目标。仅支持 SDR，8 位输入使用 RGBA8，10 位输入使用 RGB10A2。两种显示路径的中间图像位深均不保证桌面输出位深。
- Qt 将视频、普通 QWidget 控制栏、播放信息和字幕一起合成。RHI 路径通过 `frameSubmitted` 确认提交，GPU 完成读取另有事件查询。暂停时重新创建目标会使用保留帧重绘。
- 若 Qt 重建了不同的图形设备，当前会话会报错并结束，需要重新打开视频。

在视频画面上点击右键可切换全速播放与调试信息。首次成功提交后登记最近文件，返回时记住播放位置。播放器支持音轨切换、内封文本字幕和 PGS 位图字幕。

## 进度条预览

鼠标悬停或拖动时，进度条上方显示指针所在时间和附近的关键帧。停留时不会继续逐帧解码，松开滑块仍按指针位置跳转。浮层由 [timelinePreviewWidget.ui](ui/forms/timelinePreviewWidget.ui) 定义，按关键帧时间缓存缩略图，图片数据上限为 8 MiB。未能取图时仍可查看时间。

首次需要取图时，`thumbnailReader` 启动低优先级线程，独立打开同一文件，用 FFmpeg 软件解码关键帧并缩放到 192 × 108 以内。它不使用主播放的硬件帧队列。预览读取量计入播放信息。快速移动时只保留最新位置，利用已有索引在同一关键帧区间复用图片。空闲 3 秒后关闭预览输入并释放解码器，切换文件或关闭播放页时回收整个预览会话。

## 验证

运行 [tests/decoderSelectionTests.pro](tests/decoderSelectionTests.pro) 可检查随附 FFmpeg 的解码器选择。软解保留默认实现。硬解优先使用符合要求的默认解码器，否则在同一编码的其他实现中匹配设备类型、帧格式和硬件上下文。此测试无需显卡，实际播放能力仍取决于设备与片源。

用同一套 Qt 单独构建并运行 [tests/frameExchangeTests.pro](tests/frameExchangeTests.pro)，可在无需显卡和视频文件的情况下验证旧回执、跳转、停止与最小化时的交接逻辑。

运行 [tests/softwareVideoTests.pro](tests/softwareVideoTests.pro) 可用内存样帧验证 RGB32、RGB30、有限范围与全范围切换，以及转换缓冲区轮换和销毁后保留的画面。

在支持 D3D12VA 的机器上构建并运行 [tests/d3d12DeviceTests.pro](tests/d3d12DeviceTests.pro)，可独立检查外部 D3D12 设备的生命周期。测试连续创建和销毁六次解码上下文，检查延迟释放和每轮结束时的引用计数，无需打开窗口或视频。

回归测试可分别选择六种播放方案，播放 8 位和 10 位 SDR 样片，覆盖常速、全速、暂停后全屏、连续跳转、音轨切换、字幕显示、最小化恢复和连续换片。
