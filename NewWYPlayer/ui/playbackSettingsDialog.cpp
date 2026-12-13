#include "playbackSettingsDialog.h"
#include "ui_playbackSettingsDialog.h"
#include "videoFrameAdapter.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QStyle>

playbackSettingsDialog::playbackSettingsDialog(QSettings &settings, QWidget *parent)
    : QDialog(parent), mSettings(settings), mUi(new Ui::playbackSettingsDialog) {
    mUi->setupUi(this);
    mRows = {
        {mUi->backend0, {mUi->h264Result0, mUi->hevcResult0, mUi->av1EightResult0, mUi->av1TenResult0}},
        {mUi->backend1, {mUi->h264Result1, mUi->hevcResult1, mUi->av1EightResult1, mUi->av1TenResult1}},
        {mUi->backend2, {mUi->h264Result2, mUi->hevcResult2, mUi->av1EightResult2, mUi->av1TenResult2}},
        {mUi->backend3, {mUi->h264Result3, mUi->hevcResult3, mUi->av1EightResult3, mUi->av1TenResult3}},
        {mUi->backend4, {mUi->h264Result4, mUi->hevcResult4, mUi->av1EightResult4, mUi->av1TenResult4}},
        {mUi->backend5, {mUi->h264Result5, mUi->hevcResult5, mUi->av1EightResult5, mUi->av1TenResult5}}
    };
    for (int i = 0; i < mRows.size(); ++i) {
        const auto &row = mRows.at(i);
        connect(row.button, &QRadioButton::clicked, this, [this, i] {
            mSettings.setValue("playback/decoderBackend", i);
        });
        if (int(savedBackend(i)) != i) {
            row.button->setEnabled(false);
            row.button->setToolTip(tr("当前构建未包含 CUDA Toolkit"));
            for (auto *cell : row.cells)
                setStatus(cell, tr("未编译"), row.button->toolTip());
        }
    }
    loadBackend();
    mTimeout.setSingleShot(true);
    connect(&mTimeout, &QTimer::timeout, this, [this] {
        mTimedOut = true;
        mProcess.kill();
    });
    connect(&mProcess, &QProcess::finished, this, [this](int code, QProcess::ExitStatus state) {
        if (mTimedOut) finishProbe(tr("检测超时，请稍后重试"));
        else if (code || state != QProcess::NormalExit) finishProbe(tr("检测进程异常退出"));
        else finishProbe({});
    });
    connect(&mProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finishProbe(mProcess.errorString());
    });
    connect(mUi->detect, &QPushButton::clicked, this, &playbackSettingsDialog::startDetection);
    connect(mUi->closeDialog, &QPushButton::clicked, this, &QDialog::close);
    connect(this, &QDialog::finished, this, &playbackSettingsDialog::cancelDetection);
}

playbackSettingsDialog::~playbackSettingsDialog() {
    mProcess.disconnect(this);
    cancelDetection();
}

void playbackSettingsDialog::showEvent(QShowEvent *event) {
    loadBackend();
    QDialog::showEvent(event);
}

void playbackSettingsDialog::loadBackend() {
    const auto backend = savedBackend(mSettings.value("playback/decoderBackend", int(decoderBackend::dxva2)).toInt());
    mRows.at(int(backend)).button->setChecked(true);
}

void playbackSettingsDialog::setStatus(QLabel *label, const QString &text, const QString &reason) {
    label->setText(text);
    label->setToolTip(reason);
    label->setAccessibleDescription(reason);
    label->setProperty("probeError", !reason.isEmpty());
    label->style()->unpolish(label);
    label->style()->polish(label);
}

void playbackSettingsDialog::startDetection() {
    if (mCurrent >= 0 || mProcess.state() != QProcess::NotRunning) return;
    mHasErrors = false;
    mUi->detect->setEnabled(false);
    mUi->detect->setText(tr("检测中…"));
    for (const auto &row : mRows) {
        if (!row.button->isEnabled()) continue;
        for (auto *cell : row.cells) setStatus(cell, tr("等待中"));
    }
    probeNext();
}

void playbackSettingsDialog::probeNext() {
    while (++mCurrent < mRows.size()) {
        const auto &row = mRows.at(mCurrent);
        if (!row.button->isEnabled()) continue;
        mUi->probeHint->setText(tr("正在检测 %1 的解码与画面输出…").arg(row.button->text()));
        for (auto *cell : row.cells) setStatus(cell, tr("检测中"));
        mTimedOut = false;
        mTimeout.start(15000);
        mProcess.start(QCoreApplication::applicationFilePath(),
                       {QStringLiteral("--probe-backend"), QString::number(mCurrent)});
        return;
    }
    mCurrent = -1;
    mUi->detect->setEnabled(true);
    mUi->detect->setText(tr("重新检测"));
    mUi->probeHint->setText(mHasErrors ? tr("检测完成。将鼠标悬停在未通过的项目上查看原因。")
                                         : tr("检测完成。结果仅适用于所测格式，不代表所有片源。"));
}

void playbackSettingsDialog::finishProbe(const QString &error) {
    mTimeout.stop();
    const auto results = QJsonDocument::fromJson(mProcess.readAllStandardOutput()).array();
    mProcess.readAllStandardError();
    if (mCurrent < 0) return;
    QString failure = error;
    const auto &row = mRows.at(mCurrent);
    if (failure.isEmpty() && results.size() != row.cells.size())
        failure = tr("未收到完整的检测结果");
    for (int column = 0; column < row.cells.size(); ++column) {
        auto *cell = row.cells.at(column);
        if (!failure.isEmpty() || !results.at(column).isString()) {
            setStatus(cell, tr("检测失败"), failure.isEmpty() ? tr("检测结果无效") : failure);
            mHasErrors = true;
            continue;
        }
        const auto reason = results.at(column).toString();
        mHasErrors |= !reason.isEmpty();
        setStatus(cell, reason.isEmpty() ? tr("通过") : tr("未通过"), reason);
    }
    probeNext();
}

void playbackSettingsDialog::cancelDetection() {
    if (mCurrent < 0) return;
    mTimeout.stop();
    for (int i = mCurrent; i < mRows.size(); ++i) {
        const auto &row = mRows.at(i);
        if (row.button->isEnabled())
            for (auto *cell : row.cells) setStatus(cell, tr("未检测"));
    }
    mCurrent = -1;
    mProcess.kill();
    mUi->detect->setEnabled(true);
    mUi->detect->setText(tr("重新检测"));
    mUi->probeHint->setText(tr("检测已取消，可以重新检测。"));
}
