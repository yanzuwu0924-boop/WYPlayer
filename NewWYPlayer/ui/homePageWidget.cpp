#include "homePageWidget.h"
#include "ui_homePageWidget.h"

#include <QDir>
#include <QFileInfo>
#include <QHeaderView>

homePageWidget::homePageWidget(QWidget *parent)
    : QWidget(parent), mUi(new Ui::homePageWidget) {
    mUi->setupUi(this);
    setAttribute(Qt::WA_StyledBackground);
    mUi->recentFiles->header()->setSectionResizeMode(QHeaderView::Stretch);
    connect(mUi->openVideo, &QPushButton::clicked, this, &homePageWidget::browseRequested);
    connect(mUi->settingsButton, &QPushButton::clicked, this, &homePageWidget::settingsRequested);
    connect(mUi->lastVideo, &QPushButton::clicked, this, [this] { emit fileRequested(mLastFile); });
    connect(mUi->recentFiles, &QTreeWidget::itemActivated, this,
            [this](QTreeWidgetItem *item) { emit fileRequested(item->data(0, Qt::UserRole).toString()); });
}

homePageWidget::~homePageWidget() = default;

void homePageWidget::setRecentFiles(const QStringList &paths) {
    mUi->recentFiles->clear();
    for (const auto &path : paths) {
        const QFileInfo file(path);
        auto *row = new QTreeWidgetItem(mUi->recentFiles, {file.fileName(), QDir::toNativeSeparators(file.absolutePath())});
        row->setData(0, Qt::UserRole, path);
        row->setToolTip(0, QDir::toNativeSeparators(path));
        row->setToolTip(1, QDir::toNativeSeparators(path));
    }
    mUi->historyStack->setCurrentWidget(paths.isEmpty() ? mUi->emptyHistoryPage : mUi->recentPage);
}

void homePageWidget::setLastFile(const QString &path) {
    mLastFile = path;
    auto label = mUi->lastVideo->fontMetrics().elidedText(QFileInfo(path).fileName(), Qt::ElideMiddle, 220);
    mUi->lastVideo->setText(tr("播放上次视频 · %1").arg(label.replace('&', "&&")));
    mUi->lastVideo->setToolTip(QDir::toNativeSeparators(path));
    mUi->lastVideo->setVisible(!path.isEmpty());
}

void homePageWidget::setNotice(const QString &message) {
    mUi->homeNotice->setText(message);
    mUi->homeNotice->setVisible(!message.isEmpty());
}
