#include "homePage.h"
#include "homeBanner.h"
#include <QtWidgets>

homePage::homePage(QWidget *parent)
    : QWidget(parent), mLastFile(new QPushButton),
      mEmptyHistory(new QLabel(tr("把视频文件拖到这里即可播放"))), mHistory(new QTreeWidget) {
    setObjectName("homePage");
    auto *home = new QVBoxLayout(this);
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
    open->setObjectName("primary");
    actions->addWidget(open);
    mLastFile->setObjectName("lastFile");
    mLastFile->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    actions->addWidget(mLastFile);
    actions->addStretch();
    hero->addLayout(actions);
    hero->addStretch();
    home->addWidget(banner);
    connect(open, &QPushButton::clicked, this, &homePage::browseFiles);
    connect(mLastFile, &QPushButton::clicked, this, [this] { emit playFile(mCurrent); });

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
    connect(mHistory, &QTreeWidget::itemActivated, this,
            [this](QTreeWidgetItem *item) { emit playFile(item->data(0, Qt::UserRole).toString()); });
    home->addWidget(mHistory, 1);
}

void homePage::setRecent(const QStringList &paths) {
    mHistory->clear();
    for (const QString &path : paths) {
        QFileInfo file(path);
        auto *row =
            new QTreeWidgetItem(mHistory, {file.fileName(), QDir::toNativeSeparators(file.absolutePath())});
        row->setData(0, Qt::UserRole, path);
        for (int column = 0; column < 2; ++column)
            row->setToolTip(column, QDir::toNativeSeparators(path));
    }
    mEmptyHistory->setVisible(paths.isEmpty());
    mHistory->setVisible(!paths.isEmpty());
}

void homePage::setLastFile(const QString &path) {
    mCurrent = path;
    QString name = QFileInfo(mCurrent).fileName();
    QString shortName = mLastFile->fontMetrics().elidedText(name, Qt::ElideMiddle, 220);
    mLastFile->setText(tr("播放上次视频") + "  ·  " + shortName);
    mLastFile->setToolTip(QDir::toNativeSeparators(mCurrent));
    mLastFile->setVisible(!mCurrent.isEmpty());
}
