#include "videoFileSelection.h"

#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QMimeData>
#include <QStandardPaths>

QFileDialog *videoFileSelection::createDialog(QWidget *parent, const QString &lastFile) {
    const auto directory = lastFile.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::MoviesLocation)
                                              : QFileInfo(lastFile).absolutePath();
    auto *dialog = new QFileDialog(parent, QObject::tr("打开视频"), directory,
        QObject::tr("视频文件 (*.mp4 *.mkv *.mov *.avi *.ts *.m2ts *.webm *.flv *.wmv *.mpg *.mpeg *.m4v);;所有文件 (*)"));
    dialog->setFileMode(QFileDialog::ExistingFile);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    return dialog;
}

QString videoFileSelection::droppedPath(const QDropEvent &event) {
    const auto urls = event.mimeData()->urls();
    if (!(event.possibleActions() & Qt::CopyAction) || urls.size() != 1 || !urls.front().isLocalFile())
        return {};
    const auto path = urls.front().toLocalFile();
    return QFileInfo(path).isFile() ? path : QString();
}
