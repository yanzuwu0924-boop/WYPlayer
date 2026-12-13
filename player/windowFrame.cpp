#include "windowFrame.h"
#include <QtWidgets>
#include <QWKWidgets/widgetwindowagent.h>

void installPlayerWindowFrame(QWidget *host, QWidget *header) {
    auto *agent = new QWK::WidgetWindowAgent(host);
    if (!agent->setup(host))
        return;
    agent->setTitleBar(header);
    for (auto *button : header->findChildren<QPushButton *>())
        agent->setHitTestVisible(button);

    using windowRole = QWK::WindowAgentBase;
    auto captionButton = [&](windowRole::SystemButton role, ushort glyph, const QString &label) {
        auto *button = new QToolButton(header);
        button->setObjectName(role == windowRole::Close ? "captionClose" : "caption");
        button->setText(QChar(glyph));
        button->setToolTip(label);
        button->setAccessibleName(label);
        button->setFixedWidth(46);
        button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
        header->layout()->addWidget(button);
        agent->setSystemButton(role, button);
        return button;
    };
    auto *minimize = captionButton(windowRole::Minimize, 0xe921, QObject::tr("最小化"));
    auto *maximize = captionButton(windowRole::Maximize, 0xe922, QObject::tr("最大化"));
    auto *close = captionButton(windowRole::Close, 0xe8bb, QObject::tr("关闭"));
    QObject::connect(minimize, &QToolButton::clicked, host, &QWidget::showMinimized);
    QObject::connect(maximize, &QToolButton::clicked, host, [host] {
        if (host->isMaximized())
            host->showNormal();
        else
            host->showMaximized();
    });
    QObject::connect(close, &QToolButton::clicked, host, &QWidget::close);
    QObject::connect(host->windowHandle(), &QWindow::windowStateChanged, maximize,
                     [maximize](Qt::WindowState state) {
                         const bool restore = state == Qt::WindowMaximized;
                         maximize->setText(QChar(restore ? 0xe923 : 0xe922));
                         const QString label = restore ? QObject::tr("还原") : QObject::tr("最大化");
                         maximize->setToolTip(label);
                         maximize->setAccessibleName(label);
                     });
}
