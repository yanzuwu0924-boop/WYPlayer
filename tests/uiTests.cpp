#include "../player/playerWindow.h"
#include <QtWidgets>
#include <QtTest/QTest>
#include <windows.h>
#include <cstdio>

namespace {
template<class F> bool waitFor(F predicate, int timeout = 8000) {
    QElapsedTimer elapsed; elapsed.start();
    while (!predicate() && elapsed.elapsed() < timeout) QTest::qWait(10);
    return predicate();
}
QPushButton *button(QWidget &root, const QString &text) {
    for (auto *value : root.findChildren<QPushButton *>()) if (value->text() == text) return value;
    return nullptr;
}
void capture(QWidget &root, const QString &path) {
    const auto rect = root.frameGeometry();
    root.screen()->grabWindow(0, rect.x(), rect.y(), rect.width(), rect.height()).save(path);
}
}

int main(int argc, char **argv) {
    QApplication::setAttribute(Qt::AA_UseDesktopOpenGL);
    QApplication::setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);
    QApplication app(argc, argv); setvbuf(stdout, nullptr, _IONBF, 0);
    app.setOrganizationName("WYPlayerTests"); app.setApplicationName("DebugOverlay");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, QDir::currentPath() + "/ui-test-settings");
    QSettings settings; settings.clear(); settings.setValue("ui/dark", true);
    bool ok = true;
    auto check = [&](bool value, const char *name) { printf("%s %s\n", value ? "PASS" : "FAIL", name); ok &= value; };
    {
        playerWindow root; root.setWindowFlag(Qt::WindowStaysOnTopHint); root.show(); QTest::qWait(250);
        auto *pages=root.findChild<QStackedWidget *>("pageStack");
        auto *page=root.findChild<QWidget *>("playbackPage");
        auto *dock=root.findChild<QWidget *>("dock");
        auto *video=root.findChild<QWidget *>("videoScreen");
        check(pages && page && dock && video,"Qt page hierarchy exposes home, playback and native video host");
        if(!pages||!page||!dock||!video)return 1;
        check(pages->count()==2 && pages->currentWidget()->objectName()=="homePage","startup uses the Qt home page without a playback dock");
        check(dock->parentWidget()==page,"transport belongs to playback page");
        auto *toggle = root.findChild<QCheckBox *>("showPlaybackDebug");
        auto *overlay = root.findChild<QLabel *>("playbackDebugOverlay");
        auto *dialog = root.findChild<QDialog *>("playbackSettings");
        check(toggle && overlay && dialog, "settings expose persisted debug toggle and overlay");
        if (!toggle || !overlay || !dialog) return 1;
        check(!toggle->isChecked() && !overlay->isVisible(), "debug overlay defaults off");
        QComboBox *decoder = nullptr;
        for (auto *combo : root.findChildren<QComboBox *>()) if (combo->findData(3) >= 0) decoder = combo;
        if (!decoder) return 1;
        dialog->show(); decoder->showPopup(); QTest::qWait(150); capture(*dialog, "overlay-dark-dropdown.png"); decoder->hidePopup(); dialog->hide();
        if (auto *theme = button(root, QStringLiteral("白天模式"))) theme->click();
        dialog->show(); decoder->showPopup(); QTest::qWait(150); capture(*dialog, "overlay-light-dropdown.png"); decoder->hidePopup(); dialog->hide();
        if (auto *theme = button(root, QStringLiteral("黑暗模式"))) theme->click();
        toggle->setChecked(true); check(!overlay->isVisible(), "enabled overlay stays hidden on home page");
        for (int backend = 0; backend < 5; ++backend) {
            printf("BACKEND %d\n", backend);
            decoder->setCurrentIndex(decoder->findData(backend));
            root.requestFile(QFileInfo("thread-control.mkv").absoluteFilePath());
            check(waitFor([&] { return overlay->isVisible() && overlay->text().contains("320") && overlay->text().contains("10-bit"); }), "hardware playback exposes source resolution and color depth");
            QTest::qWait(650);
            const QImage overlayImage = overlay->grab().toImage();
            check(overlayImage.pixelColor(overlayImage.width() / 2, overlayImage.height() - 8).alpha() > 100,
                  "statistics have a translucent background for readability");
            check(overlay->text().contains("FPS") && (overlay->text().contains("kB/s") || overlay->text().contains("MB/s")), "overlay refreshes frame rate and file throughput");
            check(overlay->testAttribute(Qt::WA_TransparentForMouseEvents) && overlay->windowFlags().testFlag(Qt::WindowTransparentForInput), "overlay passes pointer input through to video");
            const auto native = reinterpret_cast<HWND>(overlay->winId());
            check((GetWindowLongPtrW(native, GWL_EXSTYLE) & WS_EX_TRANSPARENT) != 0, "native overlay window is input transparent");
            capture(root, QString("overlay-window-%1.png").arg(backend));
            root.move(root.pos() + QPoint(15, 10));
            check(waitFor([&] { return overlay->pos() == video->mapToGlobal(QPoint(16,16)); }), "debug overlay follows player movement");
            toggle->setChecked(false); check(!overlay->isVisible(), "toggle hides overlay immediately");
            toggle->setChecked(true); check(overlay->isVisible(), "toggle restores overlay during playback");
            auto *full = button(root, QStringLiteral("全屏")); if (!full) return 1; full->click();
            check(waitFor([&] { return root.isFullScreen() && overlay->isVisible(); }), "debug overlay remains visible in fullscreen");
            check(pages->currentWidget()==page && dock->parentWidget()==page,"fullscreen retains the same Qt page and transport parent");
            QTest::qWait(150);
            const QSize pictureSize=video->size();
            QTest::qWait(1400);
            root.raise();root.activateWindow();QTest::qWait(100);
            // Repeated fullscreen iterations can start with the cursor already at the target point.
            QCursor::setPos(video->mapToGlobal(QPoint(70,80)));QTest::qWait(120);
            QCursor::setPos(video->mapToGlobal(QPoint(video->width()/2+17,video->height()/2)));
            check(waitFor([&]{return dock->isVisible();}),"Qt pointer lookup reveals fullscreen transport over native video");
            auto *pause=root.findChild<QPushButton *>("transport");
            const auto *hit=QApplication::widgetAt(pause->mapToGlobal(pause->rect().center()));
            printf("Qt hit=%s dock=%d page=%dx%d video=%dx%d active=%d\n",hit?hit->metaObject()->className():"null",dock->isVisible(),page->width(),page->height(),video->width(),video->height(),root.isActiveWindow());
            check(hit==pause || (hit && pause->isAncestorOf(hit)),"Qt transport receives pointer input above native video");
            pause->setChecked(true);QTest::qWait(1200);
            check(dock->isVisible(),"paused fullscreen keeps playback controls visible");
            pause->setChecked(false);QTest::qWait(1200);
            check(video->size()==pictureSize,"fullscreen control visibility does not resize video");
            check(overlay->isVisible(), "debug overlay survives idle fullscreen controls hiding");
            if (backend == 2) capture(root, "overlay-cuda-fullscreen.png");
            if (backend == 4) capture(root, "overlay-software-fullscreen.png");
            root.showMinimized(); QTest::qWait(150); check(!overlay->isVisible(), "minimizing hides floating statistics");
            root.showFullScreen(); check(waitFor([&] { return overlay->isVisible(); }), "restoring shows statistics again");
            if (auto *exit = button(root, QStringLiteral("退出全屏"))) exit->click();
            auto *stop = button(root, QStringLiteral("停止")); if (!stop) return 1; stop->click();
            check(waitFor([&] { return decoder->isEnabled() && !overlay->isVisible(); }), "stop clears floating statistics and releases playback");
        }
        settings.sync(); check(settings.value("ui/showPlaybackDebug").toBool(), "debug preference is saved");
        root.close();
    }
    {
        playerWindow root; root.show(); QTest::qWait(100);
        check(root.findChild<QCheckBox *>("showPlaybackDebug")->isChecked(), "new player restores debug preference");
        check(!root.findChild<QLabel *>("playbackDebugOverlay")->isVisible(), "restored setting does not show stale statistics on home");
        root.close();
    }
    return ok ? 0 : 1;
}
