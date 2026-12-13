#include "videoFrameExchange.h"
#include <QCoreApplication>
#include <QScopeGuard>
#include <QSemaphore>
#include <QTest>
#include <QThread>

/// 使用不带像素的帧验证调度线程与 Qt 之间的提交协议。
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    using result = videoFrameExchange::result;
    videoFrameExchange exchange;
    QSemaphore notifications;
    QObject::connect(&exchange, &videoFrameExchange::refreshRequested,
                     &app, [&] { notifications.release(); }, Qt::QueuedConnection);
    auto notified = [&] {
        return QTest::qWaitFor([&] { return notifications.available() != 0; }, 2000)
               && notifications.tryAcquire();
    };

    QList<result> outcomes;
    QScopedPointer<QThread> worker(QThread::create([&] {
        videoFrame frame;
        outcomes.append(exchange.publish(frame));
        frame.generation = 1;
        outcomes.append(exchange.publish(frame));
        outcomes.append(exchange.publish(frame));
    }));
    auto cleanup = qScopeGuard([&] { exchange.stop(); worker->wait(); });
    worker->start();

    if (!notified()) return 1;
    const auto old = exchange.pending();
    exchange.invalidate(1);
    if (!notified()) return 2;
    const auto current = exchange.pending();
    if (current.generation != 1 || current.ticket == old.ticket) return 3;
    exchange.acknowledge(old.ticket);
    if (exchange.pending().ticket != current.ticket) return 4;
    exchange.acknowledge(current.ticket);
    if (!notified()) return 5;
    exchange.stop();
    if (!worker->wait(2000)) return 6;
    if (outcomes != QList<result>{result::cancelled, result::submitted, result::cancelled}) return 7;

    videoFrameExchange minimized;
    QObject::connect(&minimized, &videoFrameExchange::refreshRequested,
                     &app, [&] { notifications.release(); }, Qt::QueuedConnection);
    minimized.setHidden(true);
    for (int i = 0; i < 100; ++i)
        if (minimized.publish({}) != result::hidden) return 8;
    minimized.setHidden(false);
    if (!notified() || minimized.pending().ticket != 100 || notifications.available()) return 9;
    qInfo() << "PASS: seek, stale acknowledgements, submission, cancellation, minimized playback";
    return 0;
}
