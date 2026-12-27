#include "ProcessMetrics.h"
#include "ResourceHub.h"
#include <QMutex>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <chrono>
#include <unistd.h>
#include <cmath>

namespace ProcessMetrics {
static QByteArray bytes(const QString &path){QFile file(path);return file.open(QIODevice::ReadOnly)?file.readAll():QByteArray();}
static Snapshot scan(const QString &root) {
    const auto kernel=[&](const QString &name){return root=="/proc"?ResourceHub::proc(name):bytes(root+"/"+name);};
    Snapshot result;result.ticksPerSecond=qMax(1L,sysconf(_SC_CLK_TCK));
    result.at=QDateTime::currentDateTime();
    result.monotonicMs=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    bool ok=false;const double uptime=kernel("uptime").split(' ').value(0).toDouble(&ok);
    if(ok&&std::isfinite(uptime)&&uptime>=0)result.bootTicks=quint64(uptime*result.ticksPerSecond);
    if(root=="/proc")result.cores=qMax(1L,sysconf(_SC_NPROCESSORS_ONLN));
    else{
        int cores=0;
        for(const auto &line:kernel("stat").split('\n'))
            if(line.startsWith("cpu")&&line.size()>3&&line[3]>='0'&&line[3]<='9')++cores;
        result.cores=qMax(1,cores);
    }
    for(const auto &entry:QDir(root).entryList(QDir::Dirs|QDir::NoDotAndDotDot)) {
        const int pid=entry.toInt(&ok);if(!ok||pid<=0)continue;
        const QString stat=QString::fromLocal8Bit(bytes(root+"/"+entry+"/stat"));const int left=stat.indexOf('('),right=stat.lastIndexOf(')');
        if(left<0||right<=left)continue;
        const auto fields=stat.mid(right+2).simplified().split(' ');if(fields.size()<22)continue;
        Process process;process.pid=pid;process.name=stat.mid(left+1,right-left-1);process.parentPid=fields[1].toInt(&ok);if(!ok)continue;
        process.startTicks=fields[19].toULongLong(&ok);if(!ok)continue;
        const auto user=fields[11].toULongLong(&ok);if(!ok)continue;
        const auto system=fields[12].toULongLong(&ok);if(!ok)continue;process.ticks=user+system;
        const auto pages=fields[21].toLongLong(&ok);if(!ok||pages<0)continue;
        process.rssMb=double(pages)*sysconf(_SC_PAGESIZE)/1048576.;
        process.state=fields[0];process.uid=QFileInfo(root+"/"+entry).ownerId();
        process.executable=QFileInfo(root+"/"+entry+"/exe").symLinkTarget();result.processes.insert(pid,process);
    }
    return result;
}
Snapshot read(const QString &root) {
    if(root!="/proc")return scan(root);
    // Activity history and system monitor run on worker threads in Fences.
    // Publish a complete immutable generation for both, including PID start times.
    static QMutex lock;
    static Snapshot saved;
    QMutexLocker guard(&lock);
    const auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    if(!saved.monotonicMs || ms-saved.monotonicMs>=950)saved=scan(root);
    return saved;
}
QMap<QString,Group> aggregate(const Snapshot &now,const Snapshot &before,const QHash<int,QString> &roots,const QStringList &selected,qint64 maxIntervalMs) {
    QMap<QString,Group> groups;const qint64 elapsed=now.monotonicMs-before.monotonicMs;
    const bool validTime=before.monotonicMs>0&&elapsed>0&&elapsed<=maxIntervalMs&&before.bootTicks>0&&now.bootTicks>=before.bootTicks
        &&std::abs((now.bootTicks-before.bootTicks)*1000./qMax(1L,now.ticksPerSecond)-elapsed)<2000.;
    QSet<QString> allowed;for(const auto &id:selected)allowed.insert(id);
    for(const auto &process:now.processes) {
        int ancestor=process.pid;QString owner;QSet<int> visited;
        while(ancestor>0&&!visited.contains(ancestor)&&visited.size()<64) {
            visited.insert(ancestor);
            if(roots.contains(ancestor)){owner=roots.value(ancestor);break;}
            const auto it=now.processes.constFind(ancestor);if(it==now.processes.cend())break;ancestor=it->parentPid;
        }
        if(owner.isEmpty()||!allowed.contains(owner))continue;
        auto &group=groups[owner];++group.processes;group.rssMb+=process.rssMb;
        if(!validTime)continue;
        const auto old=before.processes.constFind(process.pid);quint64 delta=0;bool known=false;
        if(old!=before.processes.cend()&&old->startTicks==process.startTicks&&process.ticks>=old->ticks){delta=process.ticks-old->ticks;known=true;}
        else if(process.startTicks>=before.bootTicks&&process.startTicks<=now.bootTicks){delta=process.ticks;known=true;}
        if(known)group.cpuPercent=qMax(0.,group.cpuPercent)+delta*100000./qMax(1L,now.ticksPerSecond)/elapsed;
    }
    for(auto &group:groups)if(group.cpuPercent>=0)group.cpuPercent=qMin(group.cpuPercent,now.cores*100.);
    return groups;
}
}

#include "../../../shared/async-work/BackgroundTask.h"
#include <QDBusConnection>
#include <QDBusMessage>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>

namespace ProcessMetrics {
static quint64 birth(int pid){
    const auto value=bytes(QString("/proc/%1/stat").arg(pid));
    const int end=value.lastIndexOf(')');
    return end>0?value.mid(end+2).simplified().split(' ').value(19).toULongLong():0;
}
bool isCurrent(int pid,quint64 start){return start && birth(pid)==start;}
QVariantMap memory(int pid,quint64 start){
    struct Entry{quint64 birth=0;qint64 at=-10000;QVariantMap info;};
    static QMutex lock;static QHash<int,Entry> saved;
    const qint64 ms=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    QMutexLocker guard(&lock);
    if(saved.size()>128)for(auto it=saved.begin();it!=saved.end();)it=ms-it->at>10000?saved.erase(it):++it;
    auto &entry=saved[pid];if(entry.birth==start&&ms-entry.at<4500)return entry.info;
    entry={start,ms,{}};
    if(!start || birth(pid)!=start)return {};
    const auto lines=bytes(QString("/proc/%1/smaps_rollup").arg(pid)).split('\n');
    for(const auto &line:lines){
        const auto parts=line.simplified().split(' ');if(parts.size()<2)continue;
        if(parts[0]=="Pss:")entry.info["pssKiB"]=parts[1].toLongLong();
        if(parts[0]=="Rss:")entry.info["rssKiB"]=parts[1].toLongLong();
        if(parts[0]=="SwapPss:")entry.info["swapPssKiB"]=parts[1].toLongLong();
    }
    if(birth(pid)!=start)entry.info.clear();
    return entry.info;
}
Inventory::Inventory(QObject *p):QObject(p){
    QDBusConnection::sessionBus().registerObject("/org/kylin/Lqui/ProcessResources",this,QDBusConnection::ExportScriptableInvokables|QDBusConnection::ExportScriptableSlots);
}
QString Inventory::Processes(){
    if(!calledFromDBus())return {};
    const auto request=message();const auto bus=connection();setDelayedReply(true);
    const bool started=BackgroundTask::run(this,[]{
        const auto catalog=QJsonDocument::fromJson(bytes(":/framework/components.json")).object()["components"].toArray();
        QSet<QString> names;QStringList suffixes;
        for(const auto &v:catalog){const auto c=v.toObject();for(const auto &n:c["processNames"].toArray())names.insert(n.toString());if(c.contains("scriptSuffix"))suffixes<<c["scriptSuffix"].toString();}
        QJsonArray rows;
        for(const auto &p:read().processes){
            if(p.uid!=int(getuid())||p.state=="Z")continue;
            QString script;
            if(p.name.startsWith("python")){
                script=QFile::decodeName(bytes(QString("/proc/%1/cmdline").arg(p.pid)).split('\0').value(1));
                bool match=false;for(const auto &suffix:suffixes)match|=script.endsWith(suffix);
                if(!match)script.clear();
            }
            if(!names.contains(p.name)&&script.isEmpty())continue;
            auto row=QJsonObject::fromVariantMap(memory(p.pid,p.startTicks));row["pid"]=p.pid;row["name"]=p.name;
            for(const char *key:{"pssKiB","rssKiB","swapPssKiB"})if(!row.contains(key))row[key]=QJsonValue::Null;
            if(!script.isEmpty())row["script"]=script;
            if(birth(p.pid)==p.startTicks)rows.append(row);
        }
        return QString::fromUtf8(QJsonDocument(rows).toJson(QJsonDocument::Compact));
    },[request,bus](const QString &rows){bus.send(request.createReply(rows));},
      [request,bus]{bus.send(request.createErrorReply(QDBusError::Failed,"资源采样失败"));});
    if(!started)bus.send(request.createErrorReply(QDBusError::Failed,"资源采样正在退出"));
    return {};
}
}
