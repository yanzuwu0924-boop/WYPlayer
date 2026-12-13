#include "../player/playerWindow.h"
#include "../player/playback.h"
#include "../player/videoScreen.h"
#include <QtWidgets>
#include <QtTest/QTest>
#include <cstdio>
#include <cstdlib>

namespace {
template<class F> bool waitFor(F predicate, int ms = 10000) {
    QElapsedTimer timer; timer.start();
    while (!predicate() && timer.elapsed() < ms) QTest::qWait(10);
    return predicate();
}
QPushButton *button(playerWindow &root, const QString &text) {
    for (auto *value : root.findChildren<QPushButton *>()) if (value->text() == text) return value;
    return nullptr;
}
void choose(QPushButton *value, double data) {
    for (auto *action : value->menu()->actions()) if (qFuzzyCompare(action->data().toDouble(), data)) { action->trigger(); return; }
}
qint64 timeMs(playerWindow &root) {
    const auto text = root.findChild<QLabel *>("playbackTime")->text().section('/', 0, 0).trimmed().split(':');
    return text.size() == 3 ? (text[0].toLongLong() * 3600 + text[1].toLongLong() * 60 + text[2].toLongLong()) * 1000 : -1;
}
void closePlayer(playerWindow &root) {
    root.close();
    if (!waitFor([&] { return !root.isVisible(); })) { printf("FAIL close timeout\n"); std::_Exit(2); }
    QTest::qWait(30);
}
QString record(const QString &path) {
    QSettings settings; settings.sync(); settings.beginGroup("playbackPositions");
    for (const auto &group : settings.childGroups())
        if (settings.value(group + "/path").toString() == path) return "playbackPositions/" + group;
    return {};
}
qint64 stored(const QString &path) {
    const auto key = record(path); QSettings settings; settings.sync();
    return key.isEmpty() ? -1 : settings.value(key + "/positionMs", -1).toLongLong();
}
}

int main(int argc, char **argv) {
    QApplication::setAttribute(Qt::AA_UseDesktopOpenGL);
    QApplication::setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);
    QApplication app(argc, argv); setvbuf(stdout, nullptr, _IONBF, 0);
    app.setOrganizationName("WYPlayerTests"); app.setApplicationName("PreferencesResume");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, QDir::currentPath() + "/preferences-test-settings");
    QSettings settings; settings.clear();
    bool ok = true; auto check = [&](bool value, const char *label) { printf("%s %s\n", value ? "PASS" : "FAIL", label); ok &= value; };
    const auto a = QFileInfo("thread-control.mkv").absoluteFilePath();
    const auto b = QFileInfo("thread-resume-b.mkv").absoluteFilePath();
    if (!QFileInfo::exists(b) && !QFile::copy(a, b)) return 2;
    {
        playerWindow root; root.show();
        root.findChild<QComboBox *>("decoderBackend")->setCurrentIndex(4);
        choose(root.findChild<QPushButton *>("playbackRate"), 1.5);
        root.findChild<QSlider *>("playbackVolume")->setValue(37);
        root.findChild<QPushButton *>("videoAspect")->menu()->actions().last()->trigger();
        root.findChild<QCheckBox *>("fullSpeedPlayback")->setChecked(true);
        root.findChild<QCheckBox *>("showPlaybackDebug")->setChecked(true);
        root.findChild<QLineEdit *>("videoPath")->setText(a);
        closePlayer(root);
    }
    {
        playerWindow root; root.show();
        auto *decoder = root.findChild<QComboBox *>("decoderBackend");
        check(decoder->currentData().toInt() == 4 && root.findChild<QComboBox *>("videoRenderer")->currentIndex() == 4, "decoder and matching renderer restore together");
        check(root.findChild<QCheckBox *>("fullSpeedPlayback")->isChecked(), "full speed preference restores");
        check(root.findChild<QPushButton *>("playbackRate")->text() == "1.5x" && !root.findChild<QPushButton *>("playbackRate")->isEnabled(), "speed restores even when full speed disables its control");
        check(root.findChild<QSlider *>("playbackVolume")->value() == 37, "volume restores");
        check(root.findChild<QPushButton *>("videoAspect")->menu()->actions().last()->isChecked(), "aspect preference restores");
        check(root.findChild<QCheckBox *>("showPlaybackDebug")->isChecked() && root.findChild<QLineEdit *>("videoPath")->text() == a, "debug switch and input path restore");
        root.findChild<QCheckBox *>("fullSpeedPlayback")->setChecked(false);
        choose(root.findChild<QPushButton *>("playbackRate"), 1.0);
        root.findChild<QSlider *>("playbackVolume")->setValue(0);
        root.findChild<QPushButton *>("videoAspect")->menu()->actions().first()->trigger();
        root.requestFile(a);
        auto *timeline = root.findChild<QSlider *>("playbackTimeline");
        check(waitFor([&] { return timeline->isEnabled() && timeMs(root) > 0; }), "fresh video starts normally");
        button(root, QStringLiteral("暂停"))->click();
        timeline->setValue(qRound(8000.0 / 62000 * timeline->maximum())); QTest::qWait(450);
        check(waitFor([&] { return stored(a) >= 7900; }, 6500), "periodic checkpoint persists paused preview");
        root.requestFile(b);
        check(waitFor([&] { return timeMs(root) >= 0 && timeMs(root) < 3000 && !decoder->isEnabled(); }), "switch opens a different video at its own position");
        check(stored(a) >= 7900, "switching files saves previous video progress");
        QTest::qWait(300); button(root, QStringLiteral("暂停"))->click();
        timeline->setValue(qRound(13000.0 / 62000 * timeline->maximum())); QTest::qWait(400);
        closePlayer(root);
        check(stored(b) >= 12900, "closing active playback saves its position");
    }
    {
        playerWindow root; root.show();
        root.findChild<QComboBox *>("decoderBackend")->setCurrentIndex(3);
        root.requestFile(a);
        auto *timeline = root.findChild<QSlider *>("playbackTimeline");
        check(waitFor([&] { return timeline->isEnabled() && timeMs(root) >= 8000; }), "bookmark resumes across player recreation and backend change");
        root.requestFile(b);
        check(waitFor([&] { return timeMs(root) >= 13000; }), "each video restores an independent bookmark");
        closePlayer(root);
    }
    {
        const auto key = record(a); check(!key.isEmpty(), "resume record exists before stale-file check");
        settings.setValue(key + "/fileSize", -2); settings.sync();
        playerWindow root; root.show(); root.requestFile(a);
        auto *timeline = root.findChild<QSlider *>("playbackTimeline");
        check(waitFor([&] { return timeline->isEnabled() && timeMs(root) > 0 && timeMs(root) < 4000; }), "changed file fingerprint ignores stale bookmark");
        root.findChild<QCheckBox *>("fullSpeedPlayback")->setChecked(true);
        check(waitFor([&] { return root.findChild<QComboBox *>("decoderBackend")->isEnabled(); }), "natural EOF returns to home");
        check(stored(a) < 0, "natural EOF clears completed video bookmark");
        root.findChild<QCheckBox *>("fullSpeedPlayback")->setChecked(false);
        root.requestFile(a);
        check(waitFor([&] { return timeline->isEnabled() && timeMs(root) > 0 && timeMs(root) < 4000; }), "completed video reopens from the beginning");
        closePlayer(root);
    }
    videoScreen screen; screen.resize(774, 438); screen.show();
    for (int backend = 0; backend < 5; ++backend) {
        playbackSession session(a, static_cast<decoderBackend>(backend), screen.open(backend == 2), false, 3000);
        session.setPaused(true); session.setVolume(0); session.start();
        check(waitFor([&] { return session.presentedFrames() > 0 || session.isFinished(); }) &&
              session.presentedFrames() > 0 && session.positionMs() >= 3000 && session.positionMs() < 3300,
              "each backend resumes before presenting its first paused frame");
        QTest::qWait(100); check(session.presentedFrames() == 1, "initial resume preview remains paused");
        session.stop(); session.wait(); check(!session.reachedEnd(), "manual stop is distinct from natural EOF");
        screen.clear();
    }
    {
        playbackSession session(a, decoderBackend::software, screen.open(false), false, 3000);
        session.setPaused(true); session.seekTo(6000); session.start();
        check(waitFor([&] { return session.presentedFrames() > 0 || session.isFinished(); }) &&
              session.presentedFrames() > 0 && session.positionMs() >= 6000 && session.positionMs() < 6300,
              "user seek while opening overrides saved resume position");
        session.stop(); session.wait(); screen.clear();
    }
    return ok ? 0 : 1;
}
