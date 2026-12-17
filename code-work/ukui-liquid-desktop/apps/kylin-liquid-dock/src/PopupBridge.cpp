#include "PopupBridge.h"
#include "../../ukui-panel-liquid/src/AsyncServiceLaunch.h"
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <functional>

namespace {
QString cliBin()
{
    return QDir::homePath() + QStringLiteral("/.local/bin/liquid-cli");
}

QStringList anchorArgs(const QString &flag, const QRect &anchor)
{
    return {flag, QStringLiteral("--anchor"),
            QStringLiteral("%1,%2,%3,%4").arg(anchor.x()).arg(anchor.y()).arg(anchor.width()).arg(anchor.height())};
}

bool callThen(const QDBusMessage &message, QObject *owner, const std::function<void(bool ok)> &done)
{
    const auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        done(false);
        return false;
    }
    auto copy = message;
    copy.setAutoStartService(false);
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(copy, 1000), owner);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner, [watcher, done] {
        QDBusPendingReply<> reply = *watcher;
        watcher->deleteLater();
        done(!reply.isError());
    });
    return true;
}
}

PopupBridge::PopupBridge(QObject *parent)
    : QObject(parent)
{
}

bool PopupBridge::toggleStartMenu()
{
    auto liquid = QDBusMessage::createMethodCall(liquidStartService(), QStringLiteral("/StartButton"),
                                                 liquidStartService(), QStringLiteral("Toggle"));
    return callThen(liquid, this, [this](bool ok) {
        if (ok)
            return;
        auto fallback = QDBusMessage::createMethodCall(startService(), startPath(), startInterface(),
                                                       QStringLiteral("toggle"));
        const QString program = QDir::homePath() + QStringLiteral("/.local/bin/ukui-kaishicaidan-v2");
        callOrLaunch(fallback, program, {});
    });
}

bool PopupBridge::openStartMenu(int x, int y)
{
    auto liquid = QDBusMessage::createMethodCall(liquidStartService(), QStringLiteral("/StartButton"),
                                                 liquidStartService(), QStringLiteral("Open"));
    liquid.setArguments({x, y});
    return callThen(liquid, this, [this, x, y](bool ok) {
        if (ok)
            return;
        auto fallback = QDBusMessage::createMethodCall(startService(), startPath(), startInterface(),
                                                       QStringLiteral("toggle"));
        Q_UNUSED(x);
        Q_UNUSED(y);
        const QString program = QDir::homePath() + QStringLiteral("/.local/bin/ukui-kaishicaidan-v2");
        callOrLaunch(fallback, program, {});
    });
}

bool PopupBridge::toggleCalendar(const QRect &anchor)
{
    auto call = QDBusMessage::createMethodCall(calendarService(), QStringLiteral("/Calendar"), calendarService(),
                                               QStringLiteral("Toggle"));
    call.setArguments({anchor.x(), anchor.y(), anchor.width(), anchor.height()});
    const QString program = qEnvironmentVariable("LQUI_CALENDAR_LAUNCHER",
                                                 QDir::homePath() + QStringLiteral("/.local/bin/lqui-calendar"));
    return callOrLaunch(call, program, {
        QStringLiteral("--anchor"),
        QStringLiteral("%1,%2,%3,%4").arg(anchor.x()).arg(anchor.y()).arg(anchor.width()).arg(anchor.height())
    });
}

bool PopupBridge::openControlCenter(const QRect &anchor, const QString &page)
{
    auto call = QDBusMessage::createMethodCall(controlService(), QStringLiteral("/ControlCenter"),
                                               controlService(), QStringLiteral("Open"));
    call.setArguments({page, anchor.x(), anchor.y(), anchor.width(), anchor.height()});
    const QString program = qEnvironmentVariable("LQUI_CONTROL_CENTER_LAUNCHER",
                                                 QDir::homePath() + QStringLiteral("/.local/bin/kylin-lqui-control-center"));
    return callOrLaunch(call, program, {
        QStringLiteral("--page"), page,
        QStringLiteral("--anchor"),
        QStringLiteral("%1,%2,%3,%4").arg(anchor.x()).arg(anchor.y()).arg(anchor.width()).arg(anchor.height())
    });
}

bool PopupBridge::toggleAiStation(const QRect &anchor)
{
    auto call = QDBusMessage::createMethodCall(aiService(), QStringLiteral("/Cli"), aiService(), QStringLiteral("ToggleAt"));
    call.setArguments({anchor.x(), anchor.y(), anchor.width(), anchor.height()});
    return callOrLaunch(call, cliBin(), anchorArgs(QStringLiteral("--toggle"), anchor));
}

bool PopupBridge::openAiPreferences(const QRect &anchor)
{
    auto call = QDBusMessage::createMethodCall(aiService(), QStringLiteral("/Cli"), aiService(),
                                               QStringLiteral("PreferencesAt"));
    call.setArguments({anchor.x(), anchor.y(), anchor.width(), anchor.height()});
    return callOrLaunch(call, cliBin(), anchorArgs(QStringLiteral("--settings"), anchor));
}

bool PopupBridge::captureAi(const QRect &anchor)
{
    auto call = QDBusMessage::createMethodCall(aiService(), QStringLiteral("/Cli"), aiService(),
                                               QStringLiteral("CaptureAt"));
    call.setArguments({anchor.x(), anchor.y(), anchor.width(), anchor.height()});
    return callOrLaunch(call, cliBin(), anchorArgs(QStringLiteral("--capture"), anchor));
}
