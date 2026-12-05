#include "demoWindow.h"
#include <QApplication>
#include <QDebug>
#include <exception>

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setApplicationName("NewWYPlayer");

    try {
        demoWindow window;
        window.show();
        return app.exec();
    } catch (const std::exception &error) {
        qCritical() << error.what();
        return 1;
    }
}
