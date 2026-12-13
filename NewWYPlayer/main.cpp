#include "demoWindow.h"
#include "playbackSessionManager.h"
#include <QApplication>
#include <QDebug>
#include <QStyleHints>
#include <QSurfaceFormat>
#include <exception>

int main(int argc, char **argv) {
    // 关闭窗口交换链的垂直同步，播放节奏由 playbackSession 控制。
    auto format = QSurfaceFormat::defaultFormat();
    format.setSwapInterval(0);
    QSurfaceFormat::setDefaultFormat(format);

    QApplication app(argc, argv);
    app.setOrganizationName("NewWYPlayer");
    app.setApplicationName("NewWYPlayer");
    app.setQuitOnLastWindowClosed(false);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    app.styleHints()->setColorScheme(Qt::ColorScheme::Dark);
#endif

    try {
        playbackSessionManager sessions;
        demoWindow window(sessions);
        QObject::connect(&sessions, &playbackSessionManager::readyToQuit, &app, &QCoreApplication::quit,
                         Qt::QueuedConnection);
        window.show();
        const auto arguments = app.arguments();
        if (arguments.size() > 1)
            window.openFile(arguments.at(1));
        return app.exec();
    } catch (const std::exception &error) {
        qCritical() << error.what();
        return 1;
    }
}
