# NewWYPlayer

在 Qt Creator 中打开 `NewWYPlayer.pro`，选择 Desktop Qt 6.9.0 MSVC2022 64bit。

主窗口和六个提升控件的布局都在 `forms/`。`ui.pri` 管理界面代码、表单、SVG 图标和 QWindowKit。`playerCore.pri` 预留给后续的播放器核心。

项目复用仓库根目录 `third_party/qwindowkit` 中的依赖。需要使用其他 Qt 套件时，可通过环境变量 `QWK_DIR` 指定匹配的 QWindowKit 安装目录。
