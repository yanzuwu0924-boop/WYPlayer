# NewWYPlayer

在 Qt Creator 中打开 `NewWYPlayer.pro`，选择 Desktop Qt 6.9.0 MSVC2022 64bit。

工程根目录的 `NewWYPlayer.pro` 包含两份模块清单，`main.cpp` 是程序入口。

- `ui/` 由 `ui/ui.pri` 管理，包含界面源码、`forms/` 中的 Qt Designer 表单、`resources/` 中的 SVG 图标和 QWindowKit 配置。
- `playerCore/` 由 `playerCore/playerCore.pri` 管理，预留给后续的播放器核心。

项目复用仓库根目录 `third_party/qwindowkit` 中的依赖。需要使用其他 Qt 套件时，可通过环境变量 `QWK_DIR` 指定匹配的 QWindowKit 安装目录。
