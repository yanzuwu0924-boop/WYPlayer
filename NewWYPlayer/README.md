# NewWYPlayer

在 Qt Creator 中打开 `NewWYPlayer.pro`，选择 Desktop Qt 6.9.0 MSVC2022 64bit。

工程根目录的 `NewWYPlayer.pro` 包含两份模块清单，`main.cpp` 是程序入口。

- `ui/` 由 `ui/ui.pri` 管理，包含界面源码、`forms/` 中的 Qt Designer 表单、`resources/` 中的 SVG 图标和 QWindowKit 配置。
- `playerCore/` 由 `playerCore/playerCore.pri` 管理，包含播放调度、视频解码、三帧有界队列、硬件帧适配、D3D11 视频处理、音频和字幕管线。

仓库内附 FFmpeg 7.1。需另行准备 SDL2 x64 开发包，默认目录为 `C:/codeRes/sdl`，可通过环境变量 `SDL_DIR` 指定，构建会复制运行时 DLL。

项目复用仓库根目录 `third_party/qwindowkit` 中的依赖。需要使用其他 Qt 套件时，可通过环境变量 `QWK_DIR` 指定匹配的 QWindowKit 安装目录。

启动进入首页。可点击“打开视频”、按 Ctrl+O、拖入一个本地文件、重新打开上次选择，或双击最近播放记录。播放页可按 Ctrl+O 换片，点击左上角的返回按钮回到首页。

首页和播放器各自拥有顶层窗口，并各自读取持久化偏好。应用级 `playbackSessionManager` 持有当前播放器和正在关闭的会话。返回首页或换片时隐藏旧窗口并停止界面交互，首页或新窗口可以立即显示。收到会话的 `shutdownReady` 后，管理器在 UI 线程销毁窗口，再从容器移除该会话。退出应用时，Qt 事件循环持续运行到容器清空。

设置中可选择 DXVA2（原默认值）或 D3D11VA，下次打开视频时生效。两条路径都通过 Direct3D 11 和 QRhiWidget 呈现。使用 Qt 的 `gui-private` 头文件，构建和运行时应使用同一版本的 Qt。

## Qt Designer 预览

打开 [playbackWindow.ui](ui/forms/playbackWindow.ui) 查看标题栏和播放区域的相对位置。打开 [playbackPageWidget.ui](ui/forms/playbackPageWidget.ui) 查看视频、播放信息、字幕和控制栏的叠放关系。可从对象查看器选中被遮挡的层。要编辑控制栏内部的按钮，打开 [playbackControlsWidget.ui](ui/forms/playbackControlsWidget.ui)。

Designer 将提升控件当作普通 QWidget，表单使用真实控件生成的静态预览显示黑色主题和示例内容。播放器运行时使用各控件和统一主题。修改子表单或主题后，用相同的 Qt 套件单独构建并运行 [designerPreview.pro](ui/designer/designerPreview.pro)，再重新打开父表单，即可更新预览图。预览工具不播放视频，也不读写播放记录。

## 视频呈现

- `videoSurfaceWidget` 初始化 Qt 的 D3D11 设备，随后启动 `playbackSession`。主线程仅定期采样界面统计，视频取帧和时钟调度在会话线程。
- `videoDecoder` 把硬件帧引用放入容量为 3 的 `videoFrameQueue`。调度线程按 PTS 和音频时钟取帧、同步、准备输入。全速模式跳过时钟等待，窗口可见时仍逐帧提交。
- D3D11VA 复用 Qt 设备，直接保留解码纹理切片。DXVA2 按 LUID 匹配同一显卡，在调度线程通过 D3D9 视频处理器写入共享 RGB 纹理。三张纹理轮换，D3D9 写完后才交付。重用前检查引用释放和 D3D11 读取完成事件。设备或格式不支持时报告错误。
- `videoFrameExchange` 只允许一帧等待提交。定位时使旧代次失效，停止时解除等待。窗口最小化时保留最新画面，避免等待隐藏窗口提交而阻塞音频。
- `videoSurfaceWidget::render()` 在 Qt 渲染回调中让 D3D11 视频处理器缩放、按需转色，直接写入 Qt 离屏目标。SDR 的 NV12 对应 RGBA8，P010 对应 RGB10A2。像素无需回读系统内存。目标纹理位深不保证桌面输出位深。
- Qt 将视频、普通 QWidget 控制栏、播放信息和字幕一起合成。仅新视频帧的 `frameSubmitted` 回执计入帧率。该回执表示 Qt 已提交画面，GPU 完成读取另有事件查询。暂停时重新创建目标会使用保留帧重绘。
- 若 Qt 重建了不同的 D3D11 设备，当前会话会报错并结束，需要重新打开视频。

在视频画面上点击右键可切换全速播放与调试信息。首次成功提交后登记最近文件，返回时记住播放位置。播放器支持音轨切换、内封文本字幕和 PGS 位图字幕。

## 验证

用同一套 Qt 单独构建并运行 [tests/frameExchangeTests.pro](tests/frameExchangeTests.pro)，可在无需显卡和视频文件的情况下验证旧回执、跳转、停止与最小化时的交接逻辑。

硬件回归可分别选择两种后端，播放 NV12 和 P010 样片，覆盖常速、全速、暂停后全屏、连续跳转、音轨切换、字幕显示、最小化恢复和连续换片。
