#pragma once

#include <QCoreApplication>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QProcess>
#include <QTimer>
#include <functional>

// The Kylin Qt 5.12 backend calls an unresolved SSL_in_init on TLS shutdown,
// even after a successful response. Use the system HTTPS client for the two
// public weather endpoints on that runtime. No shell, curlrc or HTTP downgrade.
class WeatherTransfer final : public QObject {
public:
    using Completion = std::function<void(const QByteArray &)>;
    explicit WeatherTransfer(QObject *parent) : QObject(parent) {}

    ~WeatherTransfer() override { stopProcess(); }

    void start(const QNetworkRequest &request, int seconds, int limit, Completion done, bool allowHttp = false) {
        completion = std::move(done);
        maxBytes = limit;
        QTimer::singleShot(seconds * 1000, this, [this] { finish(false); });
        const QString curl = QStringLiteral("/usr/bin/curl");
        if (!QString::fromLatin1(qVersion()).startsWith("5.12.") || !QFileInfo(curl).isExecutable()) {
            auto *reply = (new QNetworkAccessManager(this))->get(request);
            m_reply = reply;
            connect(reply, &QIODevice::readyRead, this, [this, reply] { append(reply->readAll()); });
            connect(reply, &QNetworkReply::finished, this, [this, reply] {
                append(reply->readAll());
                if (m_done) return;
                finish(reply->error() == QNetworkReply::NoError);
            });
            return;
        }
        process = new QProcess(this);
        process->setStandardErrorFile(QProcess::nullDevice());
        process->setStandardInputFile(QProcess::nullDevice());
        connect(process, &QProcess::readyReadStandardOutput, this, [this] {
            append(process->readAllStandardOutput());
        });
        connect(process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) { finish(false); });
        connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                [this](int code, QProcess::ExitStatus status) {
                    append(process->readAllStandardOutput());
                    finish(status == QProcess::NormalExit && code == 0);
                });
        const QString proto = allowHttp ? QStringLiteral("=https,http") : QStringLiteral("=https");
        QStringList args{"--disable", "--silent", "--fail", "--globoff", "--location",
                         "--proto", proto, "--proto-redir", proto, "--max-redirs", "3",
                         "--max-time", QString::number(seconds), "--max-filesize", QString::number(limit)};
        for (const auto &header : request.rawHeaderList())
            args << "--header" << QString::fromLatin1(header + ": " + request.rawHeader(header));
        args << "--url" << QString::fromLatin1(request.url().toEncoded());
        process->start(curl, args);
    }

    void abort() {
        completion = {};
        m_done = true;
        stopProcess();
        if (auto *reply = m_reply.data()) {
            m_reply = nullptr;
            reply->abort();
            reply->deleteLater();
        }
        deleteLater();
    }

private:
    void stopProcess() {
        if (!process || process->state() == QProcess::NotRunning) return;
        // Reap asynchronously even if the clock disappears during a request.
        process->disconnect(this);
        process->setParent(QCoreApplication::instance());
        connect(process, &QProcess::stateChanged, process, [child=process](QProcess::ProcessState state) {
            if (state == QProcess::NotRunning) child->deleteLater();
        });
        process->kill();
        process = nullptr;
    }
    void append(const QByteArray &part) {
        if (m_done) return;
        if (part.size() > maxBytes - bytes.size()) finish(false);
        else bytes.append(part);
    }
    void finish(bool ok) {
        if (m_done || !completion) return;
        auto done = std::move(completion);
        abort();
        done(ok ? bytes : QByteArray());
    }
    Completion completion;
    QProcess *process = nullptr;
    QPointer<QNetworkReply> m_reply;
    QByteArray bytes;
    int maxBytes = 0;
    bool m_done = false;
};
