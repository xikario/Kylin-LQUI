#include "WeatherTransfer.h"
#include <QCoreApplication>
#include <QEventLoop>
#include <QUrl>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    if (argc != 2) return 2;
    const QUrl base(QString::fromLocal8Bit(argv[1]));
    if (base.scheme() != "https" || base.host() != "localhost") return 2;
    auto exercise = [&](const QString &path, bool cancel = false) {
        QEventLoop loop;
        auto *op = new WeatherTransfer(&loop);
        QByteArray result("no reply");
        QNetworkRequest request(base.resolved(QUrl(path)));
        request.setRawHeader("Accept-Language", "zh-CN");
        op->start(request, 2, 32, [&](const QByteArray &bytes) {
            result = bytes;
            loop.quit();
        });
        if (cancel) QTimer::singleShot(50, op, [op] { op->abort(); });
        QTimer::singleShot(cancel ? 300 : 3500, &loop, &QEventLoop::quit);
        loop.exec();
        return result;
    };
    if (exercise("/ok") != "ok" || exercise("/redirect") != "ok") return 3;
    if (!exercise("/large").isEmpty() || !exercise("/stream").isEmpty()) return 4;
    if (!exercise("/missing").isEmpty() || !exercise("/downgrade").isEmpty()) return 5;
    if (exercise("/slow", true) != "no reply" || !exercise("/slow").isEmpty()) return 6;
    qunsetenv("CURL_CA_BUNDLE");
    if (!exercise("/ok").isEmpty()) return 7; // Untrusted local certificate.
    return 0;
}
