#include "CastingWatch.h"
#include <QDirIterator>
#include <QFileInfo>
#include <QStandardPaths>
#include <cerrno>
#include <cstring>
#include <linux/cn_proc.h>
#include <linux/connector.h>
#include <linux/filter.h>
#include <linux/netlink.h>
#include <arpa/inet.h>
#include <sys/inotify.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace LquiEffects {
namespace {
constexpr auto installedCaster="/opt/apps/com.cvte.exceedshare/files/bin/ExceedShare";
int exitFd(int pid){
#ifdef SYS_pidfd_open
    return int(syscall(SYS_pidfd_open,pid,0));
#else
    Q_UNUSED(pid)
    return -1;
#endif
}
bool filterEvents(int fd,int trackedPid){
    // The connector's EXEC payload contains only a PID. For name-only clients
    // inspect that PID on exec/rename; discard unrelated exits in the kernel.
    sock_filter filter[]={BPF_STMT(BPF_LD|BPF_W|BPF_ABS,NLMSG_HDRLEN+sizeof(cn_msg)),
        BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K,0,7,0),
        BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K,htonl(proc_event::PROC_EVENT_EXEC),6,0),
        BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K,htonl(proc_event::PROC_EVENT_COMM),5,0),
        BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K,htonl(proc_event::PROC_EVENT_UID),4,0),
        BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K,htonl(proc_event::PROC_EVENT_EXIT),0,2),
        BPF_STMT(BPF_LD|BPF_W|BPF_ABS,NLMSG_HDRLEN+sizeof(cn_msg)+offsetof(proc_event,event_data)),
        BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K,htonl(quint32(trackedPid)),1,0),
        BPF_STMT(BPF_RET|BPF_K,0),BPF_STMT(BPF_RET|BPF_K,0xffffffff)};
    sock_fprog program{static_cast<unsigned short>(sizeof(filter)/sizeof(filter[0])),filter};
    return !setsockopt(fd,SOL_SOCKET,SO_ATTACH_FILTER,&program,sizeof(program));
}

}
CastingWatch::CastingWatch(QObject *parent,int interval):QObject(parent),fallbackMs(interval){
    settle.setSingleShot(true);settle.setInterval(100);
    connect(&settle,&QTimer::timeout,this,[this]{watchFiles();scanNow();reconcileWatches();});
    ack.setSingleShot(true);ack.setInterval(1000);
    connect(&ack,&QTimer::timeout,this,[this]{if(!processReady){connectorRejected=true;closeSource(processSource);fallback.startAligned(fallbackMs);}});
    connect(&fallback,&QTimer::timeout,this,[this]{watchFiles();scanNow();reconcileWatches();});
    onChanged(this,[this]{if(apps!=castingApps())configure();});
    configure();
}
CastingWatch::~CastingWatch(){
    closeSource(exitSource);closeSource(fileSource);closeSource(processSource);
    if(activePid || !wiredOutput.isEmpty())setCasting(false,{});
}
void CastingWatch::closeSource(QSocketNotifier *&source){
    if(!source)return;
    const int fd=int(source->socket());
    source->setEnabled(false);source->deleteLater();source=nullptr;::close(fd);
}
void CastingWatch::configure(){
    apps=castingApps();names.clear();files.clear();connectorRejected=false;needsNameEvents=false;
    for(const auto &app:apps){
        const QString value=app.trimmed();
        if(value.isEmpty())continue;
        const QString name=QFileInfo(value).fileName().left(15);
        if(!name.isEmpty())names.insert(name);
        if(QFileInfo(value).isAbsolute())files.insert(value);
        else {
            const auto inPath=QStandardPaths::findExecutable(value);
            if(!inPath.isEmpty())files.insert(inPath);
            if(value=="ExceedShare")files.insert(installedCaster);
            // A user-specified process name can be set by a wrapper or prctl;
            // watching the first matching PATH entry alone would miss those.
            else needsNameEvents=true;
        }
    }
    watchedFiles.clear();closeSource(fileSource);
    watchFiles();scanNow();reconcileWatches();
}
void CastingWatch::watchFiles(){
    if(names.isEmpty()){allLocated=true;return;}
    if(!fileSource){
        const int fd=inotify_init1(IN_NONBLOCK|IN_CLOEXEC);
        if(fd<0){allLocated=false;return;}
        fileSource=new QSocketNotifier(fd,QSocketNotifier::Read,this);
        connect(fileSource,&QSocketNotifier::activated,this,[this]{fileEvents();});
    }
    const int fd=int(fileSource->socket());
    QSet<QString> located;
    for(const auto &path:files){
        // IN_OPEN includes exec. Also watch the containing directory to re-arm
        // after a package upgrade replaces the executable inode.
        const QFileInfo info(path);
        const auto parent=info.absolutePath();
        if(!watchedFiles.values().contains(parent)){
            const int wd=inotify_add_watch(fd,QFile::encodeName(parent).constData(),IN_CREATE|IN_MOVED_TO|IN_MOVED_FROM|IN_DELETE|IN_MOVE_SELF|IN_DELETE_SELF);
            if(wd>=0)watchedFiles.insert(wd,parent);
        }
        if(!info.isFile())continue;
        const int wd=inotify_add_watch(fd,QFile::encodeName(path).constData(),IN_OPEN|IN_CLOSE_NOWRITE|IN_MOVE_SELF|IN_DELETE_SELF);
        if(wd>=0){watchedFiles.insert(wd,path);located.insert(info.fileName().left(15));}
    }
    allLocated=!needsNameEvents && located==names;
}
void CastingWatch::fileEvents(){
    alignas(inotify_event) char buf[8192];
    bool relevant=false;
    for(;;){
        const auto n=::read(int(fileSource->socket()),buf,sizeof(buf));
        if(n<0 && errno==EINTR)continue;
        if(n<=0){
            if(n<0 && errno!=EAGAIN && errno!=EWOULDBLOCK){
                closeSource(fileSource);watchedFiles.clear();allLocated=false;reconcileWatches();
            }
            break;
        }
        for(ssize_t i=0;i<n;){
            const auto *e=reinterpret_cast<const inotify_event*>(buf+i);
            const auto path=watchedFiles.value(e->wd);
            if(e->mask&IN_MOVE_SELF)inotify_rm_watch(int(fileSource->socket()),e->wd);
            if(e->mask&(IN_IGNORED|IN_MOVE_SELF|IN_DELETE_SELF))watchedFiles.remove(e->wd);
            if(e->mask&(IN_Q_OVERFLOW|IN_IGNORED|IN_MOVE_SELF|IN_DELETE_SELF) || files.contains(path) ||
               (e->len && files.contains(QDir(path).filePath(QFile::decodeName(e->name)))))relevant=true;
            i+=sizeof(*e)+e->len;
        }
    }
    if(relevant && !settle.isActive())settle.start();
}
QString CastingWatch::match(int pid) const{
    const auto dir=QString("/proc/%1").arg(pid);
    if(QFileInfo(dir).ownerId()!=getuid())return {};
    QFile file(dir+"/stat");if(!file.open(QIODevice::ReadOnly))return {};
    const auto stat=file.readAll();const int a=stat.indexOf('('),b=stat.lastIndexOf(')');
    if(a<0||b<=a||stat.mid(b+2,1)=="Z")return {};
    const auto comm=QString::fromLocal8Bit(stat.mid(a+1,b-a-1));
    return names.contains(comm)?comm:QString{};
}
void CastingWatch::setWiredOutput(const QString &output){
    if(wiredOutput==output)return;
    wiredOutput=output;
    publish();
}
void CastingWatch::publish(){
    const QString source=activePid?activeName:wiredOutput;
    if(casting()!=!source.isEmpty() || castingApp()!=source)setCasting(!source.isEmpty(),source);
}
void CastingWatch::matched(int pid,const QString &name){
    if(activePid==pid && activeName==name && (!pid || exitSource)){publish();return;}
    closeSource(exitSource);activePid=pid;activeName=name;
    if(processSource && !filterEvents(int(processSource->socket()),pid)){
        closeSource(processSource);processReady=false;connectorRejected=true;fallback.startAligned(fallbackMs);
    }
    if(pid){
        const int fd=exitFd(pid);
        if(fd>=0){
            exitSource=new QSocketNotifier(fd,QSocketNotifier::Read,this);
            connect(exitSource,&QSocketNotifier::activated,this,[this]{
                closeSource(exitSource);scanNow();reconcileWatches();
            });
        }
    }
    publish();
}
void CastingWatch::scanNow(){
    const auto current=activePid?match(activePid):QString{};
    if(!current.isEmpty()){matched(activePid,current);return;}
    if(!names.isEmpty()){
        QDirIterator it("/proc",QDir::Dirs|QDir::NoDotAndDotDot);
        while(it.hasNext()){
            it.next();bool ok=false;const int pid=it.fileName().toInt(&ok);
            if(!ok)continue;
            const auto name=match(pid);
            if(!name.isEmpty()){matched(pid,name);return;}
        }
    }
    matched(0,{});
}
void CastingWatch::reconcileWatches(){
    if(allLocated && (!activePid || exitSource)){
        fallback.stop();ack.stop();closeSource(processSource);processReady=false;return;
    }
    // Custom process names may have no executable path. Use kernel lifecycle
    // notifications for those names, and poll only when events are unavailable.
    if(!processSource && (connectorRejected || !connectProcesses())){connectorRejected=true;fallback.startAligned(fallbackMs);return;}
    if(processReady)fallback.stop();
}
bool CastingWatch::connectProcesses(){
    const int fd=socket(AF_NETLINK,SOCK_DGRAM|SOCK_NONBLOCK|SOCK_CLOEXEC,NETLINK_CONNECTOR);
    if(fd<0)return false;
    sockaddr_nl local{};local.nl_family=AF_NETLINK;local.nl_groups=CN_IDX_PROC;
    sockaddr_nl kernel{};kernel.nl_family=AF_NETLINK;
    alignas(nlmsghdr) char buf[NLMSG_SPACE(sizeof(cn_msg)+sizeof(proc_cn_mcast_op))]{};
    auto *hdr=reinterpret_cast<nlmsghdr*>(buf);hdr->nlmsg_len=NLMSG_LENGTH(sizeof(cn_msg)+sizeof(proc_cn_mcast_op));hdr->nlmsg_type=NLMSG_DONE;
    auto *c=static_cast<cn_msg*>(NLMSG_DATA(hdr));c->id.idx=CN_IDX_PROC;c->id.val=CN_VAL_PROC;c->len=sizeof(proc_cn_mcast_op);
    const auto listen=PROC_CN_MCAST_LISTEN;memcpy(c->data,&listen,sizeof(listen));
    if(!filterEvents(fd,activePid) ||
       bind(fd,reinterpret_cast<sockaddr*>(&local),sizeof(local)) ||
       sendto(fd,buf,hdr->nlmsg_len,0,reinterpret_cast<sockaddr*>(&kernel),sizeof(kernel))!=hdr->nlmsg_len){
        ::close(fd);return false;
    }
    processSource=new QSocketNotifier(fd,QSocketNotifier::Read,this);
    connect(processSource,&QSocketNotifier::activated,this,[this]{processEvents();});ack.start();return true;
}
void CastingWatch::processEvents(){
    alignas(nlmsghdr) char buf[8192];bool rescan=false;
    for(;;){
        sockaddr_nl from{};socklen_t len=sizeof(from);
        if(!processSource)break;
        auto n=recvfrom(int(processSource->socket()),buf,sizeof(buf),0,reinterpret_cast<sockaddr*>(&from),&len);
        if(n<0){
            if(errno==EINTR)continue;
            if(errno==ENOBUFS){rescan=true;continue;}
            if(errno!=EAGAIN && errno!=EWOULDBLOCK){closeSource(processSource);processReady=false;connectorRejected=true;ack.stop();fallback.startAligned(fallbackMs);}
            break;
        }
        if(!n)break;
        if(from.nl_pid)continue;
        for(auto *h=reinterpret_cast<nlmsghdr*>(buf);NLMSG_OK(h,n);h=NLMSG_NEXT(h,n)){
            if(h->nlmsg_len<NLMSG_LENGTH(sizeof(cn_msg)+sizeof(proc_event)))continue;
            const auto *c=static_cast<const cn_msg*>(NLMSG_DATA(h));
            if(c->id.idx!=CN_IDX_PROC || c->id.val!=CN_VAL_PROC || c->len<sizeof(proc_event))continue;
            proc_event ev{};memcpy(&ev,c->data,sizeof(ev));
            if(ev.what==proc_event::PROC_EVENT_NONE){
                if(!ev.event_data.ack.err){ack.stop();processReady=true;fallback.stop();rescan=true;}
                continue;
            }
            const auto pid=ev.event_data.exec.process_pid;
            if(pid!=ev.event_data.exec.process_tgid)continue;
            if(activePid==pid){rescan=true;continue;}
            if(!activePid && ev.what!=proc_event::PROC_EVENT_EXIT){
                const auto name=match(pid);
                if(!name.isEmpty())matched(pid,name);
            }
        }
    }
    if(rescan)scanNow();
}
}
