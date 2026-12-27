#include "ResourceHub.h"
#include "SharedSystemCache.h"
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QMutex>
#include <QPointer>
#include <QSocketNotifier>
#include <cerrno>
#include <sys/socket.h>
#include <linux/rtnetlink.h>
#include <unistd.h>
#include <atomic>
#include <chrono>

namespace {
const QString service="org.kylin.Lqui.Resources", path="/Resources";
std::atomic_bool localOwner{false};
// Negative means that a legacy producer's active CPU/memory channels are unknown.
std::atomic_int remoteRawMask{0};
std::atomic_bool sharedRawAvailable{false};
qint64 now(){return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
QByteArray bytes(const QString &file){QFile f(file);return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray();}
QByteArray raw(const QString &name){
    if(name!="stat" && name!="meminfo" && name!="uptime" && name!="sys/kernel/random/boot_id")return {};
    if((name=="stat" || name=="meminfo") && !SharedSystemCache::identity().isEmpty())
        return SharedSystemCache::read(name,now(),950);
    struct Entry { qint64 at=-10000; QByteArray data; };
    static QMutex lock; static QHash<QString,Entry> cache;
    QMutexLocker guard(&lock);auto &entry=cache[name];
    if(now()-entry.at>=950 && (name!="sys/kernel/random/boot_id" || entry.data.isEmpty())){
        entry.data=bytes("/proc/"+name);entry.at=now();
    }
    return entry.data;
}
QString json(const QJsonObject &o){return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));}
}

ResourceHub *ResourceHub::instance(){
    static QPointer<ResourceHub> hub;
    if(!hub)hub=new ResourceHub(qApp);
    return hub;
}
ResourceHub::ResourceHub(QObject *parent):QObject(parent){
    connect(&tick,&QTimer::timeout,this,[this]{sample(channels);});
    QTimer::singleShot(0,this,&ResourceHub::start);
}
void ResourceHub::start(){
    auto bus=QDBusConnection::sessionBus();
    bus.registerObject(path,this,QDBusConnection::ExportScriptableSlots|QDBusConnection::ExportScriptableSignals|QDBusConnection::ExportScriptableInvokables);
    clients=new QDBusServiceWatcher(this);clients->setConnection(bus);clients->setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(clients,&QDBusServiceWatcher::serviceUnregistered,this,[this](const QString &name){peer(name,0);});
    owners=new QDBusServiceWatcher(service,bus,QDBusServiceWatcher::WatchForOwnerChange,this);
    connect(owners,&QDBusServiceWatcher::serviceOwnerChanged,this,[this](const QString &,const QString &,const QString &next){
        if(next.isEmpty()){elect();return;}
        if(localMask && next!=QDBusConnection::sessionBus().baseService()){elect();return;}
        followOwner(next);
        announce();
    });
    bus.connect("org.ukui.ScreenSaver","/","org.ukui.ScreenSaver","lock",this,SLOT(screenLocked()));
    bus.connect("org.ukui.ScreenSaver","/","org.ukui.ScreenSaver","unlock",this,SLOT(screenUnlocked()));
    bus.connect("org.freedesktop.ScreenSaver","/org/freedesktop/ScreenSaver","org.freedesktop.ScreenSaver","ActiveChanged",this,SLOT(lockChanged(bool)));
    bus.connect(service,path,service,"HostAvailable",this,SLOT(tryHost()));
    bus.connect(service,path,service,"RawChannelsChanged",this,SLOT(rawChannelsChanged(int)));
    elect();
}
void ResourceHub::rawChannelsChanged(int mask){
    if(owner)return;
    ++policyRevision;
    remoteRawMask.store(mask&(Cpu|Memory));
}
void ResourceHub::followOwner(const QString &name){
    auto bus=QDBusConnection::sessionBus();
    if(producer==name && !producer.isEmpty())return;
    producer=name;sharedRawAvailable.store(false);
    owner=!bus.isConnected() || (!name.isEmpty() && name==bus.baseService());
    localOwner.store(owner);
    const auto revision=++policyRevision;
    if(!owner){
        tick.stop();watchLinks(false);demandByProcess.clear();clients->setWatchedServices({});channels=0;
        remoteRawMask.store(name.isEmpty()?0:-1);
        if(!name.isEmpty()){
            auto query=QDBusMessage::createMethodCall(name,path,service,"Status");
            query.setAutoStartService(false);
            auto *watch=new QDBusPendingCallWatcher(bus.asyncCall(query,700),this);
            connect(watch,&QDBusPendingCallWatcher::finished,this,[this,revision,name](QDBusPendingCallWatcher *w){
                const QDBusPendingReply<QString> reply=*w;w->deleteLater();
                if(owner || producer!=name || reply.isError())return;
                const auto state=QJsonDocument::fromJson(reply.value().toUtf8()).object();
                const auto cache=state["systemCache"].toString();
                sharedRawAvailable.store(!cache.isEmpty() && cache==SharedSystemCache::identity());
                if(revision==policyRevision)remoteRawMask.store(state["rawChannels"].toInt(-1));
            });
        }
    }
}
void ResourceHub::tryHost(){
    if(localMask && !owner)elect();
}
void ResourceHub::elect(){
    auto bus=QDBusConnection::sessionBus();
    if(!bus.isConnected()){followOwner({});announce();return;}
    using Bus=QDBusConnectionInterface;
    // A process displaying metrics can replace a passive host. Two active
    // consumers share the existing producer instead of displacing each other.
    const bool prefer=localMask!=0;
    auto *registry=bus.interface();
    const auto result=registry->registerService(service,prefer?Bus::ReplaceExistingService:Bus::DontQueueService,
                                                prefer?Bus::DontAllowReplacement:Bus::AllowReplacement);
    const bool ours=result.isValid() && result.value()==Bus::ServiceRegistered;
    followOwner(ours?bus.baseService():registry->serviceOwner(service).value());
    announce();
}
void ResourceHub::announce(){
    auto bus=QDBusConnection::sessionBus();
    const bool listen=!owner && localMask;
    if(listen!=listening){
        if(listen)listening=bus.connect(service,path,service,"Updated",this,SLOT(receive(QString)));
        else {bus.disconnect(service,path,service,"Updated",this,SLOT(receive(QString)));listening=false;}
    }
    if(owner){peer(QDBusConnection::sessionBus().baseService(),localMask);return;}
    auto m=QDBusMessage::createMethodCall(service,path,service,"Subscribe");m.setAutoStartService(false);m<<localMask;
    QDBusConnection::sessionBus().asyncCall(m,1200);
}
void ResourceHub::demand(QObject *consumer,int mask){
    if(mask && !demandByView.contains(consumer))
        connect(consumer,&QObject::destroyed,this,[this,consumer]{
            demand(consumer,0);demandByView.remove(consumer);
        });
    if(!mask&&!demandByView.contains(consumer))return;
    demandByView[consumer]=mask;
    int combined=0;for(int n:demandByView)combined|=n;
    if(combined==localMask)return;
    const bool presenceChanged=bool(localMask)!=bool(combined);
    localMask=combined;
    if(!clients)return; // Initial election uses the most recent demand.
    if(presenceChanged && (localMask || owner))elect();
    else announce();
    if(owner && !localMask && channels)emit HostAvailable();
}
void ResourceHub::Subscribe(int mask){
    if(owner && calledFromDBus())peer(message().service(),mask&31);
}
void ResourceHub::peer(const QString &name,int mask){
    const int newInterest=mask & ~demandByProcess.value(name);
    if(mask){
        if(!demandByProcess.contains(name)&&name!=QDBusConnection::sessionBus().baseService())clients->addWatchedService(name);
        demandByProcess[name]=mask;
    }else{demandByProcess.remove(name);clients->removeWatchedService(name);}
    int next=0;for(int n:demandByProcess)next|=n;
    if(next==channels){
        // A returning network-only client may otherwise keep a stale rate
        // indefinitely when the last physical interface is down.
        if(newInterest && !values.isEmpty()){
            if(name==QDBusConnection::sessionBus().baseService())emit frames.available(values);
            else{
                auto msg=QDBusMessage::createTargetedSignal(name,path,service,"Updated");
                msg<<json(values);QDBusConnection::sessionBus().send(msg);
            }
        }
        return;
    }
    const int added=next&~channels;
    const bool rawChanged=((next^channels)&(Cpu|Memory))!=0;
    channels=next;
    if(rawChanged && !locked)emit RawChannelsChanged(channels&(Cpu|Memory));
    if(added&Cpu)total=idle=0;
    if(added&Network){networkAt=-10000;metrics.updateNetwork({},now());}
    if(!(next&Network) || (added&Network))watchLinks(!locked && (next&Network));
    refreshTimer();
    if(added)QTimer::singleShot(0,this,[this,added]{sample(added);});
}
ResourceHub::~ResourceHub(){
    watchLinks(false);
}

void ResourceHub::watchLinks(bool enabled){
    if(!enabled){
        if(linkEvents){
            const int fd=int(linkEvents->socket());
            linkEvents->setEnabled(false);linkEvents->deleteLater();linkEvents=nullptr;
            ::close(fd);
        }
        networkEmpty=false;
        return;
    }
    if(linkEvents)return;
    // Subscribe before taking the first snapshot: an adapter appearing in
    // between will be either in the snapshot or in the queued kernel events.
    const int fd=::socket(AF_NETLINK,SOCK_RAW|SOCK_NONBLOCK|SOCK_CLOEXEC,NETLINK_ROUTE);
    if(fd<0)return;
    sockaddr_nl addr{};
    addr.nl_family=AF_NETLINK;addr.nl_groups=RTMGRP_LINK;
    if(::bind(fd,reinterpret_cast<sockaddr*>(&addr),sizeof(addr))<0){::close(fd);return;}
    linkEvents=new QSocketNotifier(fd,QSocketNotifier::Read,this);
    connect(linkEvents,&QSocketNotifier::activated,this,[this,fd]{
        alignas(nlmsghdr) char buffer[8192];
        bool changed=false;
        for(;;){
            sockaddr_nl sender{};
            socklen_t length=sizeof(sender);
            auto received=::recvfrom(fd,buffer,sizeof(buffer),0,reinterpret_cast<sockaddr*>(&sender),&length);
            if(received<0){
                if(errno==EINTR)continue;
                if(errno==ENOBUFS){changed=true;continue;}
                if(errno!=EAGAIN && errno!=EWOULDBLOCK){watchLinks(false);refreshTimer();}
                break;
            }
            if(!received)break;
            if(sender.nl_pid!=0)continue;
            for(auto *msg=reinterpret_cast<nlmsghdr*>(buffer);NLMSG_OK(msg,received);msg=NLMSG_NEXT(msg,received))
                changed |= msg->nlmsg_type==RTM_NEWLINK || msg->nlmsg_type==RTM_DELLINK || msg->nlmsg_type==NLMSG_OVERRUN;
            // A truncated batch still means that the kernel's link snapshot changed.
            if(received>0)changed=true;
        }
        if(changed && networkEmpty && owner && (channels&Network) && !locked){
            networkEmpty=false;networkAt=-10000;
            sample(Network);
            refreshTimer();
        }
    });
}

void ResourceHub::refreshTimer(){
    const bool fast=channels&(Cpu|Memory) || ((channels&Network) && !networkEmpty);
    if(!owner || locked || (!fast && !(channels&(Thermal|Gpu)))){tick.stop();return;}
    tick.startAligned(fast?2000:10000);
}

QByteArray ResourceHub::ReadProc(const QString &name){return owner?raw(name):QByteArray();}
QByteArray ResourceHub::proc(const QString &name){
    const int bit=name=="stat"?Cpu:name=="meminfo"?Memory:0;
    if(localOwner.load() || sharedRawAvailable.load() || !(remoteRawMask.load()&bit))return raw(name);
    auto m=QDBusMessage::createMethodCall(service,path,service,"ReadProc");m.setAutoStartService(false);m<<name;
    const QDBusReply<QByteArray> reply=QDBusConnection::sessionBus().call(m,QDBus::Block,700);
    return reply.isValid()?reply.value():raw(name);
}
QVariantMap ResourceHub::ReadSystem(){
    if(!owner)return {};
    return {{"stat",raw("stat")},{"meminfo",raw("meminfo")}};
}
ResourceHub::SystemFiles ResourceHub::systemFiles(){
    const int mask=remoteRawMask.load();
    if(localOwner.load() || sharedRawAvailable.load() || mask==0)return {raw("stat"),raw("meminfo")};
    if(mask<0)return {proc("stat"),proc("meminfo")};
    auto msg=QDBusMessage::createMethodCall(service,path,service,"ReadSystem");
    msg.setAutoStartService(false);
    const QDBusReply<QVariantMap> reply=QDBusConnection::sessionBus().call(msg,QDBus::Block,700);
    if(reply.isValid()){
        const auto files=reply.value();
        if(!files.isEmpty())return {files.value("stat").toByteArray(),files.value("meminfo").toByteArray()};
    }
    return {raw("stat"),raw("meminfo")};
}
void ResourceHub::receive(const QString &data){
    if(!owner&&localMask)emit frames.available(QJsonDocument::fromJson(data.toUtf8()).object());
}
void ResourceHub::lockChanged(bool on){
    if(locked==on)return;
    locked=on;
    if(owner && (channels&(Cpu|Memory)))emit RawChannelsChanged(locked?0:(channels&(Cpu|Memory)));
    if(owner)watchLinks(!locked && (channels&Network));
    refreshTimer();
    if(!locked && owner && channels){networkAt=-10000;sample(channels);}
}
QString ResourceHub::Status() const{
    return json({{"systemCache",SharedSystemCache::identity()},{"owner",owner},{"channels",channels},{"rawChannels",locked?0:(channels&(Cpu|Memory))},{"clients",demandByProcess.size()},
                 {"timer",tick.isActive()},{"networkWaitingForLink",networkEmpty},{"reads",counters},{"values",values}});
}
void ResourceHub::sample(int requested){
    requested &= channels;
    if(!owner||!requested||locked)return;
    const qint64 ms=now();
    auto count=[&](const QString &k){counters[k]=counters[k].toInt()+1;};
    if((requested&(Cpu|Memory)) && ms-systemAt>=900){
        systemAt=ms;
        if(requested&Cpu){
            const auto parts=raw("stat").split('\n').value(0).simplified().split(' ');
            quint64 n=0;for(int i=1;i<=8;++i)n+=parts.value(i).toULongLong();
            const quint64 rest=parts.value(4).toULongLong()+parts.value(5).toULongLong();
            values["cpu"]=(total&&n>total&&rest>=idle)?qBound(0.,100.*(1.-double(rest-idle)/(n-total)),100.):-1.;
            total=n;idle=rest;count("cpu");
        }
        if(requested&Memory){
            qint64 max=-1,avail=-1;
            for(const auto &line:raw("meminfo").split('\n')){
                if(line.startsWith("MemTotal:"))max=line.simplified().split(' ').value(1).toLongLong();
                if(line.startsWith("MemAvailable:"))avail=line.simplified().split(' ').value(1).toLongLong();
            }
            values["memoryGiB"]=max>0&&avail>=0?(max-avail)/1048576.:-1.;count("memory");
        }
    }
    if((requested&Network) && !networkEmpty && ms-networkAt>=900){
        networkAt=ms;
        bool snapshotValid=false;
        const auto interfaces=metrics.network(&snapshotValid);
        const auto rates=metrics.updateNetwork(interfaces,ms);
        if(snapshotValid && interfaces.isEmpty() && linkEvents){networkEmpty=true;refreshTimer();}
        values["down"]=rates.valid?rates.down:-1.;values["up"]=rates.valid?rates.up:-1.;count("network");
    }
    const auto slowSlot=[](qint64 time){return (time+500)/10000;};
    if((requested&Thermal) && (thermalAt<0 || (slowSlot(ms)!=slowSlot(thermalAt) && ms-thermalAt>=900))){
        thermalAt=ms;const auto thermal=metrics.temperature(ms);
        values["temperature"]=thermal.current;values["peak"]=thermal.peak;values["thermalLabel"]=thermal.label;count("thermal");
    }
    if((requested&Gpu) && (gpuAt<0 || (slowSlot(ms)!=slowSlot(gpuAt) && ms-gpuAt>=900))){
        gpuAt=ms;
        if(gpuPath.isEmpty())for(const auto &card:QDir("/sys/class/drm").entryList({"card[0-9]*"},QDir::Dirs|QDir::NoDotAndDotDot)){
            const QString candidate="/sys/class/drm/"+card+"/device/gpu_busy_percent";
            if(QFileInfo::exists(candidate)){gpuPath=candidate;break;}
        }
        bool ok=false;const int pct=gpuPath.isEmpty()?-1:bytes(gpuPath).trimmed().toInt(&ok);
        values["gpu"]=ok&&pct>=0&&pct<=100?pct:-1;count("gpu");
    }
    values["monotonicMs"]=double(ms);
    if(localMask)emit frames.available(values);
    if(demandByProcess.size()>(localMask?1:0))emit Updated(json(values));
}
