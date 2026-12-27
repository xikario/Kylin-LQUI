#pragma once
#include "StationMetrics.h"
#include "../async-work/AlignedTimer.h"
#include <QDBusContext>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <QVariantMap>
class QDBusServiceWatcher;
class QSocketNotifier;

// One producer on the session bus. Fences, the panel and the optional bar can
// each host it, so a standalone component needs no extra resident daemon.
class ResourceFrames final:public QObject {
    Q_OBJECT
signals:
    void available(const QJsonObject &values);
};

class ResourceHub final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface","org.kylin.Lqui.Resources")
public:
    enum Channel { Cpu=1, Memory=2, Gpu=4, Network=8, Thermal=16 };
    struct SystemFiles { QByteArray cpu, memory; };
    static ResourceHub *instance();
    static SystemFiles systemFiles();
    ~ResourceHub() override;
    static QByteArray proc(const QString &name);
    void demand(QObject *consumer,int mask);
    ResourceFrames frames;
    Q_SCRIPTABLE QByteArray ReadProc(const QString &name);
    Q_SCRIPTABLE QVariantMap ReadSystem();
    Q_SCRIPTABLE void Subscribe(int channels);
    Q_SCRIPTABLE QString Status() const;
signals:
    Q_SCRIPTABLE void HostAvailable();
    Q_SCRIPTABLE void RawChannelsChanged(int mask);
    Q_SCRIPTABLE void Updated(const QString &json);
private slots:
    void receive(const QString &json);
    void tryHost();
    void rawChannelsChanged(int mask);
    void lockChanged(bool);
    void screenLocked(){lockChanged(true);}
    void screenUnlocked(){lockChanged(false); }
private:
    explicit ResourceHub(QObject *parent);
    void start();
    void followOwner(const QString &name);
    void elect();
    void announce();
    void peer(const QString &name,int channels);
    void sample(int requested);
    void watchLinks(bool enabled);
    void refreshTimer();
    QString producer;
    quint64 policyRevision=0;
    StationMetrics metrics;
    QDBusServiceWatcher *owners=nullptr,*clients=nullptr;
    QHash<QObject *,int> demandByView;
    QHash<QString,int> demandByProcess;
    AlignedTimer tick;
    QSocketNotifier *linkEvents=nullptr;
    bool networkEmpty=false;
    int channels=0,localMask=0;
    bool owner=false,locked=false,listening=false;
    qint64 networkAt=-10000,thermalAt=-10000,gpuAt=-10000,systemAt=-10000;
    quint64 total=0,idle=0;
    QJsonObject values,counters;
    QString gpuPath;
};
