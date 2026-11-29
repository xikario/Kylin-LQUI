#include "SharedSystemCache.h"
#include <QCryptographicHash>
#include <QFile>
#include <QMutex>
#include <QStandardPaths>
#include <cerrno>
#include <fcntl.h>
#include <linux/magic.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <unistd.h>

namespace {
constexpr quint32 signature=0x4c515231;
constexpr int maxBytes=1024*1024;
struct Header { qint64 at; quint32 length; quint32 magic; };

QByteArray kernelFile(const QString &name){
    QFile file("/proc/"+name);
    return file.open(QIODevice::ReadOnly)?file.readAll():QByteArray{};
}
struct Slots {
    int cpu=-1, memory=-1;
    QString id;
    QMutex lock;
    Slots(){
        const auto root=QFile::encodeName(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation));
        const int dir=::open(root.constData(),O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW|O_RDONLY);
        if(dir<0)return;
        struct stat st{};struct statfs fs{};
        if(!fstat(dir,&st) && st.st_uid==getuid() && !(st.st_mode&077) &&
           !fstatfs(dir,&fs) && fs.f_type==TMPFS_MAGIC){
            const auto session=qgetenv("DBUS_SESSION_BUS_ADDRESS")+'\0'+qgetenv("DISPLAY");
            const auto prefix=".lqui-proc-v1-"+QCryptographicHash::hash(session,QCryptographicHash::Sha256).toHex().left(20);
            auto slot=[&](const QByteArray &name){
                int fd=openat(dir,(prefix+name).constData(),O_CREAT|O_RDWR|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK,0600);
                if(fd<0)return -1;
                if(fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_uid!=getuid() || (st.st_mode&077) || st.st_nlink!=1){
                    ::close(fd);return -1;
                }
                id+=QString::number(st.st_dev)+"/"+QString::number(st.st_ino)+";";
                return fd;
            };
            cpu=slot("-cpu");memory=slot("-mem");
            if(cpu<0 || memory<0)id.clear();
        }
        ::close(dir);
    }
    ~Slots(){if(cpu>=0)::close(cpu);if(memory>=0)::close(memory);}
};
Slots &storage(){static Slots files;return files;}
}
QString SharedSystemCache::identity(){return storage().id;}
QByteArray SharedSystemCache::read(const QString &name,qint64 now,qint64 lifetime){
    auto &files=storage();
    if(files.id.isEmpty())return kernelFile(name);
    QMutexLocker guard(&files.lock);
    const int fd=name=="stat"?files.cpu:files.memory;
    // The kernel releases the lock on process death. Never stall a GUI if
    // another reader is stopped in a debugger while filling its slot.
    if(flock(fd,LOCK_EX|LOCK_NB))return kernelFile(name);
    struct Unlock {int fd;~Unlock(){flock(fd,LOCK_UN);}} unlock{fd};
    Header h{};
    if(pread(fd,&h,sizeof(h),0)==sizeof(h) && h.magic==signature && h.at>=0 && h.at<=now &&
       now-h.at<lifetime && h.length && h.length<=maxBytes){
        QByteArray data(int(h.length),Qt::Uninitialized);
        if(pread(fd,data.data(),data.size(),sizeof(h))==data.size())return data;
    }
    const auto data=kernelFile(name);
    // Commit the header last: a stopped or killed writer never exposes a
    // partially written new generation to the next owner.
    if(!data.isEmpty() && data.size()<=maxBytes){
        const Header invalid{};
        if(pwrite(fd,&invalid,sizeof(invalid),0)==sizeof(invalid) &&
           pwrite(fd,data.constData(),data.size(),sizeof(h))==data.size()){
            h={now,quint32(data.size()),signature};
            if(pwrite(fd,&h,sizeof(h),0)!=sizeof(h))
                (void)!ftruncate(fd,0);
        }
    }
    return data;
}
