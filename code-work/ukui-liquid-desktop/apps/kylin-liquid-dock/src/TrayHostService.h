#pragma once
#include "EwmhWindowFilter.h"
#include <QIcon>
#include <QObject>
#include <QPixmap>
#include <QStringList>
#include <QVector>
#include <QDBusConnection>
#include <QHash>
#include <QPointer>
class QDBusServiceWatcher;

struct TrayItem {
    QString id;
    QString service;
    QString path;
    QString title;
    QString identity;
    QString iconName;
    QString status;
    QIcon pixmapIcon;
    QIcon nameIcon;
    QIcon icon() const { return pixmapIcon.isNull() ? nameIcon : pixmapIcon; }
};

class TrayHostService final : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.StatusNotifierWatcher")
    Q_PROPERTY(QStringList RegisteredStatusNotifierItems READ RegisteredStatusNotifierItems)
    Q_PROPERTY(bool IsStatusNotifierHostRegistered READ IsStatusNotifierHostRegistered)
    Q_PROPERTY(int ProtocolVersion READ ProtocolVersion)
public:
    explicit TrayHostService(QObject *parent = nullptr);
    QVector<TrayItem> items() const { return items_; }
    void activate(const QString &id, int x, int y);
    void contextMenu(const QString &id, int x, int y);
public slots:
    Q_SCRIPTABLE void RegisterStatusNotifierItem(const QString &service);
    Q_SCRIPTABLE void RegisterStatusNotifierHost(const QString &service);
    Q_SCRIPTABLE QStringList RegisteredStatusNotifierItems() const { return registered_; }
    Q_SCRIPTABLE bool IsStatusNotifierHostRegistered() const { return true; }
    Q_SCRIPTABLE int ProtocolVersion() const { return 0; }
    void onItemUnregistered(const QString &service);
signals:
    void itemsChanged();
    Q_SCRIPTABLE void StatusNotifierItemRegistered(const QString &service);
    Q_SCRIPTABLE void StatusNotifierItemUnregistered(const QString &service);
    Q_SCRIPTABLE void StatusNotifierHostRegistered();
    Q_SCRIPTABLE void StatusNotifierHostUnregistered();

private:
    void watchExisting();
    void addItem(const QString &registered);
    void removeItem(const QString &registered);
    void queryItem(const TrayItemAddress &address);
    TrayItem *find(const QString &id);
    QDBusConnection bus_;
    bool ownWatcher_ = false;
    QStringList registered_;
    QVector<TrayItem> items_;
    QHash<QString, QPointer<QDBusServiceWatcher>> watchers_;
};
