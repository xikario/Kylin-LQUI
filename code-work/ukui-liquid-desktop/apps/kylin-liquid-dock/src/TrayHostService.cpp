#include "TrayHostService.h"
#include "SniPixmap.h"
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDBusArgument>
#include <QDBusServiceWatcher>
#include <QCoreApplication>
#include <QFileInfo>
#include <QVariant>
#include <QDebug>
#include <cstdio>

namespace {
constexpr int kSniTimeoutMs = 2500;

QVariant unwrapDBus(QVariant value)
{
    if (value.userType() == qMetaTypeId<QDBusVariant>())
        value = value.value<QDBusVariant>().variant();
    return value;
}

void asyncProperty(const QString &service, const QString &path, const QString &name,
                   QObject *owner, const std::function<void(const QVariant &, bool)> &done)
{
    auto call = QDBusMessage::createMethodCall(service, path,
                                               QStringLiteral("org.freedesktop.DBus.Properties"),
                                               QStringLiteral("Get"));
    call.setArguments({QStringLiteral("org.kde.StatusNotifierItem"), name});
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, kSniTimeoutMs), owner);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, owner, [watcher, done] {
        QDBusPendingReply<QVariant> reply = *watcher;
        watcher->deleteLater();
        if (reply.isError()) {
            done({}, false);
            return;
        }
        done(unwrapDBus(reply.value()), true);
    });
}

void applySniField(TrayItem &item, const QString &field, const QVariant &value)
{
    if (field == QLatin1String("Title")) {
        const QString title = sniStringFromDBus(value);
        if (!title.isEmpty())
            item.title = title;
    } else if (field == QLatin1String("Id")) {
        const QString id = sniStringFromDBus(value);
        if (!id.isEmpty())
            item.identity = id;
    } else if (field == QLatin1String("Status")) {
        const QString status = sniStringFromDBus(value);
        if (!status.isEmpty())
            item.status = status;
    } else if (field == QLatin1String("IconName") || field == QLatin1String("AttentionIconName")) {
        const QString name = sniStringFromDBus(value);
        if (name.isEmpty())
            return;
        if (field == QLatin1String("IconName") || item.iconName.isEmpty())
            item.iconName = name;
        if (QFileInfo(name).isAbsolute() && QFileInfo::exists(name))
            item.nameIcon = QIcon(name);
        else
            item.nameIcon = QIcon::fromTheme(name, item.nameIcon);
    } else if (field == QLatin1String("IconPixmap") || field == QLatin1String("AttentionIconPixmap")) {
        const QIcon pix = sniPixmapFromDBus(value);
        if (!pix.isNull())
            item.pixmapIcon = pix;
    }
}
}

TrayHostService::TrayHostService(QObject *parent)
    : QObject(parent), bus_(QDBusConnection::sessionBus())
{
    sniRegisterDBusTypes();
    if (!bus_.isConnected())
        return;
    auto *watcher = new QDBusServiceWatcher(QStringLiteral("org.kde.StatusNotifierWatcher"), bus_,
                                            QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &, const QString &now) {
        if (now.isEmpty() && !ownWatcher_)
            watchExisting();
    });
    watchExisting();
}

void TrayHostService::watchExisting()
{
    const QString name = QStringLiteral("org.kde.StatusNotifierWatcher");
    const auto owner = bus_.interface() ? bus_.interface()->isServiceRegistered(name) : false;
    const QString hostName = QStringLiteral("org.kde.StatusNotifierHost-kylin-liquid-dock-%1")
                                 .arg(QCoreApplication::applicationPid());
    bus_.registerService(hostName);
    if (owner) {
        QDBusInterface remote(name, QStringLiteral("/StatusNotifierWatcher"), name, bus_);
        remote.setTimeout(kSniTimeoutMs);
        const auto items = remote.property("RegisteredStatusNotifierItems");
        std::fprintf(stderr, "kylin-liquid-dock SNI registered=%d\n", items.toStringList().size());
        for (const auto &item : items.toStringList())
            addItem(item);
        bus_.connect(name, QStringLiteral("/StatusNotifierWatcher"), name,
                     QStringLiteral("StatusNotifierItemRegistered"), this, SLOT(RegisterStatusNotifierItem(QString)));
        bus_.connect(name, QStringLiteral("/StatusNotifierWatcher"), name,
                     QStringLiteral("StatusNotifierItemUnregistered"), this, SLOT(onItemUnregistered(QString)));
        auto host = QDBusMessage::createMethodCall(name, QStringLiteral("/StatusNotifierWatcher"), name,
                                                   QStringLiteral("RegisterStatusNotifierHost"));
        host.setArguments({hostName});
        bus_.asyncCall(host, kSniTimeoutMs);
        return;
    }
    // Never steal the name from sni-daemon. Only become watcher if nobody owns it.
    ownWatcher_ = bus_.registerService(name);
    if (ownWatcher_) {
        bus_.registerObject(QStringLiteral("/StatusNotifierWatcher"), this,
                            QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllProperties | QDBusConnection::ExportAllSignals);
        emit StatusNotifierHostRegistered();
        const auto names = bus_.interface() ? bus_.interface()->registeredServiceNames() : QDBusReply<QStringList>();
        if (names.isValid()) {
            for (const QString &service : names.value()) {
                if (service.startsWith(QLatin1String("org.kde.StatusNotifierItem"))
                    || service.contains(QLatin1String("StatusNotifierItem")))
                    addItem(service);
            }
        }
    }
}

void TrayHostService::RegisterStatusNotifierItem(const QString &service)
{
    addItem(service);
}

void TrayHostService::RegisterStatusNotifierHost(const QString &)
{
    emit StatusNotifierHostRegistered();
}

void TrayHostService::onItemUnregistered(const QString &service)
{
    removeItem(service);
}

void TrayHostService::addItem(const QString &registered)
{
    if (registered.isEmpty() || registered_.contains(registered)) {
        queryItem(parseStatusNotifierAddress(registered));
        return;
    }
    registered_.append(registered);
    const auto address = parseStatusNotifierAddress(registered);
    TrayItem item;
    item.id = registered;
    item.service = address.service;
    item.path = address.path;
    items_.append(item);
    if (auto prev = watchers_.take(registered)) prev->deleteLater();
    auto *life = new QDBusServiceWatcher(address.service, bus_, QDBusServiceWatcher::WatchForUnregistration, this);
    watchers_.insert(registered, life);
    connect(life, &QDBusServiceWatcher::serviceUnregistered, this, [this, registered] { removeItem(registered); });
    queryItem(address);
    emit StatusNotifierItemRegistered(registered);
    emit itemsChanged();
}

void TrayHostService::removeItem(const QString &registered)
{
    registered_.removeAll(registered);
    if (auto watcher = watchers_.take(registered)) watcher->deleteLater();
    for (int i = items_.size() - 1; i >= 0; --i) {
        if (items_[i].id == registered)
            items_.removeAt(i);
    }
    emit StatusNotifierItemUnregistered(registered);
    emit itemsChanged();
}

void TrayHostService::queryItem(const TrayItemAddress &address)
{
    auto apply = [this, address](const QString &field, const QVariant &value, bool ok) {
        if (!ok)
            return;
        for (auto &item : items_) {
            if (item.service != address.service || item.path != address.path)
                continue;
            applySniField(item, field, value);
        }
        emit itemsChanged();
    };
    const QStringList fields{QStringLiteral("Id"),
                             QStringLiteral("Status"),
                             QStringLiteral("Title"),
                             QStringLiteral("IconName"),
                             QStringLiteral("AttentionIconName"),
                             QStringLiteral("IconPixmap"),
                             QStringLiteral("AttentionIconPixmap")};
    for (const QString &field : fields) {
        asyncProperty(address.service, address.path, field, this,
                      [apply, field](const QVariant &v, bool ok) { apply(field, v, ok); });
    }
}

TrayItem *TrayHostService::find(const QString &id)
{
    for (auto &item : items_) {
        if (item.id == id)
            return &item;
    }
    return nullptr;
}

void TrayHostService::activate(const QString &id, int x, int y)
{
    const auto *item = find(id);
    if (!item)
        return;
    auto call = QDBusMessage::createMethodCall(item->service, item->path,
                                               QStringLiteral("org.kde.StatusNotifierItem"), QStringLiteral("Activate"));
    call.setArguments({x, y});
    bus_.asyncCall(call, 800);
}

void TrayHostService::contextMenu(const QString &id, int x, int y)
{
    const auto *item = find(id);
    if (!item)
        return;
    auto call = QDBusMessage::createMethodCall(item->service, item->path,
                                               QStringLiteral("org.kde.StatusNotifierItem"), QStringLiteral("ContextMenu"));
    call.setArguments({x, y});
    bus_.asyncCall(call, 800);
}
