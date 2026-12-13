#include "titleBarWidget.h"
#include "playerTheme.h"
#include "ui_titleBarWidget.h"
#include <QDir>
#include <QFileInfo>
#include <QMouseEvent>
#include <QWindow>
#include <QWKWidgets/widgetwindowagent.h>
#include "playerError.h"

titleBarWidget::titleBarWidget(QWidget *parent)
    : QWidget(parent), mUi(new Ui::titleBarWidget),
      mAgent(new QWK::WidgetWindowAgent(this)),
      mRestoreIcon(playerThemeIcon(QStringLiteral(":/titlebar/restore.svg"))) {
    mUi->setupUi(this);
    applyTitleBarTheme(this);
    mUi->backButton->setIcon(playerThemeIcon(QStringLiteral(":/titlebar/back.svg")));
    mUi->minimizeButton->setIcon(playerThemeIcon(QStringLiteral(":/titlebar/minimize.svg")));
    mUi->closeButton->setIcon(playerThemeIcon(QStringLiteral(":/titlebar/close.svg")));
    mUi->currentFile->setAttribute(Qt::WA_TransparentForMouseEvents);
    mUi->brand->setAttribute(Qt::WA_TransparentForMouseEvents);
    mMaximizeIcon = playerThemeIcon(QStringLiteral(":/titlebar/maximize.svg"));
    mUi->maximizeButton->setIcon(mMaximizeIcon);
    setAttribute(Qt::WA_StyledBackground);
    connect(mUi->backButton, &QToolButton::clicked, this, &titleBarWidget::backRequested);
}

titleBarWidget::~titleBarWidget() = default;

void titleBarWidget::attachToWindow(QWidget *host) {
    if (!mAgent->setup(host))
        throw playerError(QStringLiteral("QWindowKit 标题栏初始化失败"));

#ifdef Q_OS_WIN
    // 拉伸时新露出的边缘会先显示系统底色，再由 Qt 覆盖。
    if (mAgent->setWindowAttribute(QStringLiteral("dark-mode"), true))
        mAgent->setWindowAttribute(QStringLiteral("mica"), true);
#endif
    mAgent->setTitleBar(this);
    mAgent->setSystemButton(QWK::WindowAgentBase::Minimize, mUi->minimizeButton);
    mAgent->setSystemButton(QWK::WindowAgentBase::Maximize, mUi->maximizeButton);
    mAgent->setSystemButton(QWK::WindowAgentBase::Close, mUi->closeButton);
    mAgent->setHitTestVisible(mUi->backButton);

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

void titleBarWidget::setCurrentFile(const QString &path) {
    mUi->currentFile->setText(QFileInfo(path).fileName());
    mUi->currentFile->setToolTip(QDir::toNativeSeparators(path));
    mUi->backButton->setVisible(!path.isEmpty());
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

void titleBarWidget::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton && window()->windowHandle() &&
        window()->windowHandle()->startSystemMove()) {
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}
