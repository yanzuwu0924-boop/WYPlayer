#include "../player/playback.h"
#include "../player/videoScreen.h"
#include "../player/audioPipeline.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QtTest/QTest>
#include <cstdio>
#include <cstdlib>

namespace {
template<class F> bool waitFor(F predicate, int timeout = 8000) {
    QElapsedTimer timer; timer.start();
    while (!predicate() && timer.elapsed() < timeout) QTest::qWait(5);
    return predicate();
}
}

int main(int argc, char **argv) {
    QApplication::setAttribute(Qt::AA_UseDesktopOpenGL);
    QApplication::setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);
    QApplication app(argc, argv); setvbuf(stdout, nullptr, _IONBF, 0);
    bool ok = true;
    auto check = [&](bool value, const char *label) { printf("%s %s\n", value ? "PASS" : "FAIL", label); ok &= value; };
    videoScreen screen; screen.resize(960, 540); screen.show(); QTest::qWait(100);
    const QString file = app.arguments().value(1, "thread-control.mkv");
    const int option = app.arguments().indexOf("--backend");
    const int backendIndex = option < 0 ? 3 : app.arguments().value(option + 1).toInt();
    if (backendIndex < 0 || backendIndex > 3) return 2;
    const auto backend = static_cast<decoderBackend>(backendIndex);
    const bool useGl = backend == decoderBackend::cuda;
    printf("BACKEND %d\n", backendIndex);
    {
        std::atomic<quint64> bytes{0}; audioPipeline audio(bytes);
        audio.open("thread-control.mkv", 1, 0, {}); audio.setVolume(0); audio.seek(0); audio.pause(false);
        check(waitFor([&] { audio.fill(); return audio.ready() && audio.clockMs() > 400; }), "audio producer advances without rendering or consumer fill work");
        audio.pause(true); QTest::qWait(100); auto clock = audio.clockMs(); QTest::qWait(200);
        check(audio.clockMs() == clock, "audio device clock freezes when paused");
        for (int i = 0; i < 100; ++i) audio.seek(500 + i * 10, 2.0);
        audio.seek(3000, 2.0);
        check(waitFor([&] { audio.fill(); return audio.ready() && audio.clockMs() == 3000; }), "audio uses latest seek and keeps paused output frozen");
        audio.pause(false);
        check(waitFor([&] { return audio.clockMs() > 3300; }), "audio device resumes after seek");
        // Exclude device startup/prebuffering and compare against actual elapsed time.
        QTest::qWait(150); const auto before = audio.clockMs(); QElapsedTimer elapsed; elapsed.start();
        QTest::qWait(500);
        const double ratio = double(audio.clockMs() - before) / elapsed.elapsed();
        printf("AUDIO CLOCK elapsed=%lld mediaDelta=%lld ratio=%.3f\n", elapsed.elapsed(), audio.clockMs() - before, ratio);
        check(ratio > 1.5 && ratio < 2.5, "audio media clock follows double speed");
    }
    {
        playbackSession session(file, backend, screen.open(useGl), false);
        QObject::connect(&session, &playbackSession::result, &app, [](QString s) { printf("RESULT %s\n", qPrintable(s)); });
        QObject::connect(&session, &playbackSession::audioUnavailable, &app, [&](QString s) { printf("AUDIO ERROR %s\n", qPrintable(s)); ok = false; });
        session.setVolume(0); session.start();
        check(waitFor([&] { return session.presentedFrames() > 8 || session.isFinished(); }) && !session.isFinished(), "video and independent audio producer start");
        session.setPaused(true); QTest::qWait(300);
        auto frames = session.presentedFrames(), bytes = session.bytesRead(); QTest::qWait(400);
        check(frames == session.presentedFrames() && bytes == session.bytesRead(), "paused video queue and audio PCM stop growing");
        for (int i = 0; i < 100; ++i) { session.seekTo(500 + (i % 8) * 300); QTest::qWait(1); }
        session.seekTo(3000);
        check(waitFor([&] { return session.presentedFrames() > frames && session.positionMs() >= 3000 && session.positionMs() < 3400; }), "latest rapid seek presents paused preview");
        QTest::qWait(150); frames = session.presentedFrames(); QTest::qWait(200);
        check(frames == session.presentedFrames(), "seek preview stays paused");
        session.setPlaybackRate(2.0); session.setPaused(false);
        check(waitFor([&] { return session.presentedFrames() > frames + 12; }), "resume at double speed repositions audio worker");
        session.setFullSpeed(true); QTest::qWait(20); session.setFullSpeed(false); session.setPlaybackRate(.75);
        session.seekTo(1000); QTest::qWait(350);
        check(!session.isFinished(), "full speed returns to synchronized playback");
        session.setScrubbing(true); QTest::qWait(100); session.seekTo(2500); session.setScrubbing(false);
        check(waitFor([&] { return session.positionMs() >= 2500; }), "scrub resumes at new audio/video position");
        screen.resize(1150, 650); QTest::qWait(100); screen.showFullScreen(); QTest::qWait(100); screen.showNormal();
        session.setPaused(true); QTest::qWait(200); session.stop();
        bool stopped = waitFor([&] { return session.isFinished(); }); check(stopped, "stop joins producers while queues are full");
        if (!stopped) std::_Exit(2); session.wait();
    }
    screen.clear();
    for (const auto &sample : {QString("thread-eight.mp4"), QString("thread-ten.mp4")}) {
        playbackSession session(sample, backend, screen.open(useGl), true);
        QString status; QObject::connect(&session, &playbackSession::result, &app, [&](QString s) { status = s; });
        session.start(); bool ended = waitFor([&] { return session.isFinished(); });
        check(ended, "full speed reaches natural EOF"); if (!ended) { session.stop(); session.wait(); }
        QTest::qWait(20); check(session.presentedFrames() == 120, "all 120 frames including delayed decoder frames are presented");
        printf("EOF %s frames=%llu status=%s\n", qPrintable(sample), session.presentedFrames(), qPrintable(status));
        session.wait(); screen.clear();
    }
    if (!app.arguments().contains("--nas")) {
        playbackSession session("thread-control.mkv", backend, screen.open(useGl), false);
        bool audioError = false;
        QObject::connect(&session, &playbackSession::audioUnavailable, &app, [&](QString) { audioError = true; });
        session.setVolume(0); session.start();
        check(waitFor([&] { return session.presentedFrames() > 6; }), "audio tail sample starts");
        session.seekTo(59800);
        check(waitFor([&] { return session.positionMs() > 60500 || session.isFinished(); }) && !session.isFinished(), "audio continues beyond last video frame");
        check(waitFor([&] { return session.isFinished(); }), "audio tail drains and ends session");
        session.stop(); session.wait(); check(!audioError && session.presentedFrames() > 6, "audio worker completes without decoding errors"); screen.clear();
    }
    for (int i = 0; i < 8; ++i) {
        playbackSession session(file, backend, screen.open(useGl), false);
        session.start(); QTest::qWait(i * 5); session.stop();
        bool stopped = waitFor([&] { return session.isFinished(); }); check(stopped, "stop during startup releases worker threads");
        if (!stopped) std::_Exit(2); session.wait(); screen.clear();
    }
    return ok ? 0 : 1;
}
