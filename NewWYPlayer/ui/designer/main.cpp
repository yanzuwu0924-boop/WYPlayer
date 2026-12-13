#include "ui_playbackWindow.h"
#include "playbackControlsWidget.h"
#include "playbackInfoWidget.h"
#include "playerTheme.h"
#include "subtitleWidget.h"
#include "videoSurfaceWidget.h"

#include <QApplication>
#include <QDir>
#include <QImage>
#include <QStyleHints>

// 只在手动更新 Designer 预览时运行，使用真实表单、主题和控件，不打开媒体。
int main(int argc, char **argv) {
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::Floor);
    QApplication app(argc, argv);
    app.styleHints()->setColorScheme(Qt::ColorScheme::Dark);
    QWidget window;
    Ui::playbackWindow ui;
    ui.setupUi(&window);
    applyPlayerTheme(&window);
    ui.titleBar->setCurrentFile(QStringLiteral("示例视频.mp4"));
    auto *page = ui.playback;
    auto *info = page->findChild<playbackInfoWidget *>();
    auto *controls = page->findChild<playbackControlsWidget *>();
    auto *subtitle = page->findChild<subtitleWidget *>();
    page->findChild<videoSurfaceWidget *>()->hide();
    info->setPicture(3840, 2160, QStringLiteral("10-bit · BT.709 · 有限范围"));
    info->setDecoder(QStringLiteral("D3D11VA"));
    info->setRates(60, 8.25);
    info->show();
    controls->setTimeline(1948000, true);
    controls->setPosition(728000);
    subtitle->setText(QStringLiteral("字幕预览"));

    // 让 Qt 根据两个 .ui 完成排版。仅渲染子控件，保留各浮层的透明度。
    window.ensurePolished();
    window.layout()->activate();
    window.grab();
    const QDir output(QString::fromUtf8(PREVIEW_DIR));
    const auto save = [&output](QWidget *widget) {
        QImage image(widget->size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        widget->render(&image, QPoint(), QRegion(), QWidget::DrawChildren);
        qInfo() << widget->objectName() << widget->geometry();
        return image.save(output.filePath(widget->objectName() + QStringLiteral(".png")));
    };
    if (!save(ui.titleBar) || !save(info) || !save(controls) || !save(subtitle)) return 1;
    // 窗口预览单独居中字幕，避免九宫格伸缩时拉长文字。
    subtitle->setText({});
    return save(page) ? 0 : 1;
}
