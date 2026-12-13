#include "library.h"
#include "homePage.h"
#include "playerTheme.h"
#include <QtWidgets>

mediaLibrary::mediaLibrary(QWidget *video, QSettings &settings)
    : mSettings(settings), mVideo(video),
      mHeader(new QWidget),
      mStack(new QStackedWidget),
      mHome(new homePage),
      mTheme(new QPushButton),
      mHistoryButton(new QPushButton(tr("最近播放"))),
      mOpenButton(new QPushButton(tr("打开视频"))),
      mFileName(new QLabel),
      mRecent(settings.value("library/recent").toStringList()),
      mCurrent(settings.value("video/lastPath").toString()),
      mDark(settings.value("ui/dark", false).toBool()) {
    auto *root = new QVBoxLayout(this);
    mStack->setObjectName("pageStack");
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
    mOpenButton->setToolTip(tr("打开本地视频（Ctrl+O），也可以把文件拖入窗口"));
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

    connect(mHome,&homePage::browseFiles,this,&mediaLibrary::browseFiles);
    connect(mHome,&homePage::playFile,this,&mediaLibrary::playFile);

    mStack->addWidget(mHome);
    mStack->addWidget(mVideo);
    updateHistory();
    showHome();
}

void mediaLibrary::updateHistory() {mHome->setRecent(mRecent);mHistoryButton->setEnabled(!mRecent.isEmpty());}

void mediaLibrary::updateLastFile() {mHome->setLastFile(mCurrent);}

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

QWidget *mediaLibrary::titleBar() const {return mHeader;}

void mediaLibrary::applyTheme() {
    mTheme->setText(mDark?tr("白天模式"):tr("黑暗模式"));
    applyPlayerTheme(window(),mDark);
}
