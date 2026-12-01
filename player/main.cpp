#include "playerWindow.h"
#include <QApplication>

int main(int argc, char **argv) {
    QApplication::setAttribute(Qt::AA_UseDesktopOpenGL);
    QApplication::setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);
    QApplication app(argc, argv);
    QApplication::setOrganizationName("WYPlayer");
    QApplication::setApplicationName("WYPlayer");
    playerWindow player;
    player.show();
    const auto arguments = app.arguments();
    if (arguments.size() > 1) player.requestFile(arguments.at(1));
    return app.exec();
}
