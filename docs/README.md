# WYPlayer 项目文档

## 播放架构

### [NewWYPlayer 的 QRhiWidget 渲染流程](../NewWYPlayer/README.md#视频呈现)

正式项目由 `playbackSession` 取帧并调度。DXVA2 在原始帧出队后做跨设备适配，Qt 主线程接收已准备的资源。下方流程图保留了独立 Demo 的定时器取帧和入队前转换流程。

### [D3D11、D3D9 与 QRhiWidget 播放流程图](architecture/D3D9-D3D11-QRhiWidget.png)

这张图记录独立原型 `D3D11RhiDemo` 的 SDR 视频播放流程，覆盖硬件解码、三帧队列、渲染调度和 Qt 窗口合成。原型仅处理视频，不包含音频与字幕。

- **蓝色路径**中，D3D11VA 将 YUV 纹理引用入队，渲染时再转换为 RGB。
- **橙色路径**中，DXVA2 先通过 D3D9 将画面写入共享 RGB 纹理，确认写入完成后再入队。右侧虚线标出纹理可复用的条件。
- 两条路径最终都由 D3D11 写入 `QRhiWidget` 的离屏纹理，再由 Qt 合成视频和普通控件。左侧虚线标出下一帧的调度时机。

![D3D11 与 D3D9 硬解到 QRhiWidget 的播放流程，4000 × 6000 像素](architecture/D3D9-D3D11-QRhiWidget.png)
