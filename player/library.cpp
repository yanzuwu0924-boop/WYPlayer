#include "library.h"
#include "homeBanner.h"
#include <QWKWidgets/widgetwindowagent.h>
#include <QtWidgets>
#include <QtWidgets>

mediaLibrary::mediaLibrary(QWidget *video, QSettings &settings)
    : mSettings(settings), mVideo(video),
      mHeader(new QWidget),
      mStack(new QStackedWidget),
      mHome(new QWidget),
      mTheme(new QPushButton),
      mHistoryButton(new QPushButton(tr("最近播放"))),
      mOpenButton(new QPushButton(tr("打开视频"))),
      mLastFile(new QPushButton),
      mFileName(new QLabel),
      mEmptyHistory(new QLabel(tr("把视频文件拖到这里即可播放"))),
      mHistory(new QTreeWidget),
      mRecent(settings.value("library/recent").toStringList()),
      mCurrent(settings.value("video/lastPath").toString()),
      mDark(settings.value("ui/dark", false).toBool()) {
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    root->addWidget(mHeader);
    root->addWidget(mStack, 1);

    mHeader->setObjectName("header");
    auto *bar = new QHBoxLayout(mHeader);
    bar->setContentsMargins(0, 0, 0, 0);
    bar->setSpacing(0);
    auto *tools = new QHBoxLayout;
    bar->addLayout(tools, 1);
    tools->setContentsMargins(24, 10, 12, 10);
    tools->setSpacing(8);
    auto *brand = new QLabel("WYPlayer");
    brand->setObjectName("brand");
    tools->addWidget(brand);
    tools->addSpacing(8);
    mFileName->setTextFormat(Qt::PlainText);
    mFileName->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    tools->addWidget(mFileName, 1);
    tools->addWidget(mOpenButton);
    tools->addWidget(mHistoryButton);
    tools->addWidget(mTheme);
    auto *settingsButton = new QPushButton(tr("播放设置"));
    tools->addWidget(settingsButton);
    connect(mOpenButton, &QPushButton::clicked, this, &mediaLibrary::browseFiles);
    auto *recentMenu = new QMenu(mHistoryButton);
    recentMenu->setToolTipsVisible(true);
    mHistoryButton->setMenu(recentMenu);
    connect(recentMenu, &QMenu::aboutToShow, this, [this, recentMenu] {
        recentMenu->clear();
        for (const QString &path : mRecent) {
            const QFileInfo file(path);
            const QString directory = QDir::toNativeSeparators(file.absolutePath());
            QString label = file.fileName() + "   ·   " + fontMetrics().elidedText(directory, Qt::ElideMiddle, 240);
            auto *action = recentMenu->addAction(label.replace('&', "&&"));
            action->setData(path);
            action->setToolTip(QDir::toNativeSeparators(path));
            if (file == QFileInfo(mCurrent)) {
                action->setCheckable(true);
                action->setChecked(true);
            }
        }
    });
    connect(recentMenu, &QMenu::triggered, this, [this](QAction *action) {
        emit playFile(action->data().toString());
    });
    connect(settingsButton, &QPushButton::clicked, this, &mediaLibrary::settingsRequested);
    connect(mTheme, &QPushButton::clicked, this, [this] {
        mDark = !mDark;
        mSettings.setValue("ui/dark", mDark);
        applyTheme();
    });

    auto *home = new QVBoxLayout(mHome);
    home->setContentsMargins(28, 24, 28, 24);
    home->setSpacing(12);
    auto *banner = new homeBanner;
    banner->setFixedHeight(190);
    auto *hero = new QVBoxLayout(banner);
    hero->setContentsMargins(26, 20, 26, 20);
    hero->addStretch();
    auto *heading = new QLabel(tr("本地视频"));
    heading->setObjectName("headline");
    hero->addWidget(heading);
    hero->addSpacing(8);
    auto *actions = new QHBoxLayout;
    auto *open = new QPushButton(tr("打开视频…"));
    open->setToolTip(tr("打开本地视频（Ctrl+O），也可以把文件拖入窗口"));
    mOpenButton->setToolTip(open->toolTip());
    open->setObjectName("primary");
    actions->addWidget(open);
    mLastFile->setObjectName("lastFile");
    mLastFile->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    actions->addWidget(mLastFile);
    actions->addStretch();
    hero->addLayout(actions);
    hero->addStretch();
    home->addWidget(banner);
    connect(open, &QPushButton::clicked, this, &mediaLibrary::browseFiles);
    connect(mLastFile, &QPushButton::clicked, this, [this] {
        emit playFile(mCurrent);
    });

    home->addSpacing(8);
    auto *recentTitle = new QLabel(tr("最近播放"));
    recentTitle->setObjectName("section");
    home->addWidget(recentTitle);
    mEmptyHistory->setAlignment(Qt::AlignCenter);
    mEmptyHistory->setObjectName("emptyHistory");
    home->addWidget(mEmptyHistory, 1);
    mHistory->setColumnCount(2);
    mHistory->setHeaderLabels({tr("文件名"), tr("所在文件夹")});
    mHistory->setRootIsDecorated(false);
    mHistory->setUniformRowHeights(true);
    mHistory->setSelectionMode(QAbstractItemView::SingleSelection);
    mHistory->setEditTriggers(QAbstractItemView::NoEditTriggers);
    mHistory->setTextElideMode(Qt::ElideMiddle);
    mHistory->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    mHistory->header()->setStretchLastSection(false);
    mHistory->header()->setSectionResizeMode(QHeaderView::Stretch);
    connect(mHistory, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item) {
        emit playFile(item->data(0, Qt::UserRole).toString());
    });
    home->addWidget(mHistory, 1);

    mStack->addWidget(mHome);
    mStack->addWidget(mVideo);
    updateHistory();
    showHome();
}

void mediaLibrary::updateHistory() {
    mHistory->clear();
    for (const QString &path : mRecent) {
        QFileInfo file(path);
        auto *row = new QTreeWidgetItem(mHistory, {file.fileName(), QDir::toNativeSeparators(file.absolutePath())});
        row->setData(0, Qt::UserRole, path);
        for (int column = 0; column < 2; ++column)
            row->setToolTip(column, QDir::toNativeSeparators(path));
    }
    mEmptyHistory->setVisible(mRecent.isEmpty());
    mHistory->setVisible(!mRecent.isEmpty());
    mHistoryButton->setEnabled(!mRecent.isEmpty());
}

void mediaLibrary::updateLastFile() {
    QString name = QFileInfo(mCurrent).fileName();
    QString shortName = mLastFile->fontMetrics().elidedText(name, Qt::ElideMiddle, 220);
    mLastFile->setText(tr("播放上次视频") + "  ·  " + shortName);
    mLastFile->setToolTip(QDir::toNativeSeparators(mCurrent));
    mLastFile->setVisible(!mCurrent.isEmpty());
}

void mediaLibrary::showHome() {
    mStack->setCurrentWidget(mHome);
    mHeader->show();
    mOpenButton->hide();
    mHistoryButton->hide();
    mFileName->clear();
    updateLastFile();
}

void mediaLibrary::selectFile(const QString &file, bool fullscreen) {
    mCurrent = file;
    mPlaying = true;
    videoView(fullscreen);
}

void mediaLibrary::played(const QString &file) {
    mRecent.removeAll(file);
    mRecent.prepend(file);
    mRecent = mRecent.mid(0, 60);
    mSettings.setValue("library/recent", mRecent);
    updateHistory();
}

void mediaLibrary::videoView(bool fullscreen) {
    if (!mPlaying) {
        showHome();
        return;
    }
    mStack->setCurrentWidget(mVideo);
    mHeader->setVisible(!fullscreen);
    mOpenButton->show();
    mHistoryButton->show();
    mFileName->setText(QFileInfo(mCurrent).fileName());
    mFileName->setToolTip(QDir::toNativeSeparators(mCurrent));
}

void mediaLibrary::finishVideo() {
    mPlaying = false;
    showHome();
}

void mediaLibrary::installWindowFrame() {
    auto *host = window();
    auto *agent = new QWK::WidgetWindowAgent(host);
    if (!agent->setup(host)) return;
    agent->setTitleBar(mHeader);
    for (auto *button : mHeader->findChildren<QPushButton *>())
        agent->setHitTestVisible(button);

    using windowRole = QWK::WindowAgentBase;
    auto captionButton = [&](windowRole::SystemButton role, ushort glyph, const QString &label) {
        auto *button = new QToolButton(mHeader);
        button->setObjectName(role == windowRole::Close ? "captionClose" : "caption");
        button->setText(QChar(glyph));
        button->setToolTip(label);
        button->setAccessibleName(label);
        button->setFixedWidth(46);
        button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
        mHeader->layout()->addWidget(button);
        agent->setSystemButton(role, button);
        return button;
    };
    auto *minimize = captionButton(windowRole::Minimize, 0xe921, tr("最小化"));
    auto *maximize = captionButton(windowRole::Maximize, 0xe922, tr("最大化"));
    auto *close = captionButton(windowRole::Close, 0xe8bb, tr("关闭"));
    connect(minimize, &QToolButton::clicked, host, &QWidget::showMinimized);
    connect(maximize, &QToolButton::clicked, host, [host] {
        if (host->isMaximized()) host->showNormal(); else host->showMaximized();
    });
    connect(close, &QToolButton::clicked, host, &QWidget::close);
    connect(host->windowHandle(), &QWindow::windowStateChanged, maximize, [maximize](Qt::WindowState state) {
        const bool restore = state == Qt::WindowMaximized;
        maximize->setText(QChar(restore ? 0xe923 : 0xe922));
        const QString label = restore ? tr("还原") : tr("最大化");
        maximize->setToolTip(label);
        maximize->setAccessibleName(label);
    });
}

void mediaLibrary::applyTheme() {
    const QString ink = mDark ? "#e9eff3" : "#192c36";
    const QString bg = mDark ? "#131a1e" : "#f4f6f6";
    const QString surface = mDark ? "#1b2429" : "#ffffff";
    const QString muted = mDark ? "#acbbc3" : "#52656e";
    const QString line = mDark ? "#35434a" : "#d9e1e4";
    const QString hover = mDark ? "#293d44" : "#e7f1f1";
    mTheme->setText(mDark ? tr("白天模式") : tr("黑暗模式"));
    auto *root = window();
    root->setObjectName("player");
    root->setStyleSheet(QString(R"(
        QWidget {color:%1;font:14px "Microsoft YaHei UI";}
        QWidget#player {background:%2;}
        QWidget#header {background:%3;border-bottom:1px solid %5;}
        QToolButton#caption,QToolButton#captionClose {background:transparent;border:0;font:12px "Segoe MDL2 Assets";}
        QToolButton#caption:hover,QToolButton#caption:pressed {background:%6;}
        QToolButton#captionClose:hover,QToolButton#captionClose:pressed {background:#c42b1c;color:white;}
        QWidget#dock {background:%3;border-top:1px solid %5;}
        QDialog#playbackSettings {background:%2;}
        QGroupBox {background:%3;border:1px solid %5;border-radius:8px;margin-top:10px;padding:14px 8px 6px;}
        QGroupBox::title {subcontrol-origin:margin;left:12px;padding:0 4px;color:%1;}
        QLabel {background:transparent;}
        QLabel#brand {font-size:22px;font-weight:700;}
        QLabel#headline {font-size:30px;font-weight:700;color:white;}
        QLabel#section {font-size:18px;font-weight:600;}
        QLabel#status,QLabel#emptyHistory {color:%4;}
        QLabel#emptyHistory,QTreeWidget {background:%3;border:1px solid %5;border-radius:9px;}
        QTreeWidget {outline:0;padding:6px 10px;}
        QTreeWidget::item {height:34px;padding:0 6px;}
        QTreeWidget::item:hover,QTreeWidget::item:selected {background:%6;color:%1;}
        QHeaderView::section {background:%3;color:%4;padding:6px;text-align:left;border:0;border-bottom:1px solid %5;}
        QPushButton,QComboBox,QLineEdit {background:%3;border:1px solid %5;border-radius:6px;padding:6px 12px;}
        QPushButton:hover {background:%6;}
        QPushButton:disabled,QComboBox:disabled {color:%4;}
        QPushButton#primary,QPushButton#transport {background:#146969;color:white;border:none;padding:8px 16px;font-weight:600;}
        QPushButton#primary:hover,QPushButton#transport:hover {background:#197d7b;}
        QPushButton#lastFile {background:rgba(17,35,46,190);color:white;border:1px solid #8c9ba0;padding:7px 12px;}
        QPushButton#lastFile:hover {background:#274951;}
        QLineEdit:focus,QPushButton:focus {border:1px solid #338f8e;}
        QComboBox {padding-right:30px;}
        QComboBox:hover,QComboBox:focus,QComboBox:on {border-color:#338f8e;}
        QComboBox::drop-down {subcontrol-origin:padding;subcontrol-position:top right;width:26px;background:transparent;border:0;border-left:1px solid %5;}
        QComboBox::down-arrow {image:url(:/art/chevron-down);width:12px;height:8px;}
        QComboBox QAbstractItemView {background:%3;color:%1;border:1px solid #338f8e;padding:4px;outline:0;selection-background-color:%6;selection-color:%1;}
        QComboBox QAbstractItemView::item {min-height:26px;padding:3px 6px;}
        QMenu {background:%3;color:%1;border:1px solid %5;padding:4px;}
        QMenu::item {padding:6px 20px;}
        QMenu::item:selected {background:%6;}
        QSlider::groove:horizontal {height:4px;background:%5;border-radius:2px;}
        QSlider::sub-page:horizontal {background:#29918b;border-radius:2px;}
        QSlider::handle:horizontal {background:#268981;border:2px solid %3;width:12px;margin:-6px 0;border-radius:8px;}
    )").arg(ink, bg, surface, muted, line, hover));
}
