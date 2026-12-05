#include "titleBarWidget.h"
#include "ui_titleBarWidget.h"
#include <QWKWidgets/widgetwindowagent.h>
#include <stdexcept>

titleBarWidget::titleBarWidget(QWidget *parent)
    : QWidget(parent), mUi(std::make_unique<Ui::titleBarWidget>()),
      mAgent(std::make_unique<QWK::WidgetWindowAgent>(this)),
      mRestoreIcon(QStringLiteral(":/titlebar/restore.svg")) {
    mUi->setupUi(this);
    mMaximizeIcon = mUi->maximizeButton->icon();
    setAttribute(Qt::WA_StyledBackground);
}

titleBarWidget::~titleBarWidget() = default;

void titleBarWidget::attachToWindow(QWidget *host) {
    if (!mAgent->setup(host))
        throw std::runtime_error("QWindowKit 标题栏初始化失败");

    mAgent->setTitleBar(this);
    mAgent->setSystemButton(QWK::WindowAgentBase::Minimize, mUi->minimizeButton);
    mAgent->setSystemButton(QWK::WindowAgentBase::Maximize, mUi->maximizeButton);
    mAgent->setSystemButton(QWK::WindowAgentBase::Close, mUi->closeButton);

    connect(mUi->closeButton, &QToolButton::clicked, host, &QWidget::close);
    connect(mUi->minimizeButton, &QToolButton::clicked, host, &QWidget::showMinimized);
    connect(mUi->maximizeButton, &QToolButton::clicked, host, [host] {
        if (host->isMaximized())
            host->showNormal();
        else
            host->showMaximized();
    });
    host->installEventFilter(this);
    setMaximized(host->isMaximized());
}

bool titleBarWidget::eventFilter(QObject *watched, QEvent *event) {
    if (watched == window() && event->type() == QEvent::WindowStateChange)
        setMaximized(window()->isMaximized());
    return QWidget::eventFilter(watched, event);
}

void titleBarWidget::setMaximized(bool maximized) {
    mUi->maximizeButton->setIcon(maximized ? mRestoreIcon : mMaximizeIcon);
    mUi->maximizeButton->setAccessibleName(maximized ? tr("还原") : tr("最大化"));
}
