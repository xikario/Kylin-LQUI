#include "LanxinTray.h"
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>

namespace {
const QString service=QStringLiteral("cn.lanxin-LxGtk3Plugin");
const QString item=QStringLiteral("/StatusNotifierItem");
const QString sni=QStringLiteral("org.kde.StatusNotifierItem");

std::optional<bool> blankPixmap(const QVariant &value) {
    if(value.userType()!=qMetaTypeId<QDBusArgument>())return {};
    const QDBusArgument images=value.value<QDBusArgument>();
    if(images.currentSignature()!="a(iiay)")return {};
    bool valid=false,visible=false;
    images.beginArray();
    while(!images.atEnd()) {
        int width,height;QByteArray argb;
        images.beginStructure();
        images>>width>>height>>argb;
        images.endStructure();
        if(width<=0 || height<=0 || width>1024 || height>1024 || argb.size()!=4*width*height)continue;
        valid=true;
        for(int i=0;!visible && i<argb.size();i+=4)visible=argb.at(i)!=0;
    }
    images.endArray();
    if(!valid)return {};
    return !visible;
}
}

LanxinTray::LanxinTray(QObject *parent):QObject(parent) {
    auto bus=QDBusConnection::sessionBus();
    bus.connect(service,item,sni,"NewIcon",this,SLOT(newIcon(QDBusMessage)));
    auto *watch=new QDBusServiceWatcher(service,bus,QDBusServiceWatcher::WatchForOwnerChange,this);
    connect(watch,&QDBusServiceWatcher::serviceOwnerChanged,this,[this](const QString &,const QString &old,const QString &){
        if(!old.isEmpty()){reset();emit exporterGone();}
    });
}

void LanxinTray::reset() {
    ++m_serial;m_lastIcon.invalidate();m_owner.clear();m_previousBlank.reset();m_reported=false;
}

void LanxinTray::newIcon(const QDBusMessage &signal) {
    // This exporter advertises Id="1", an empty Title and Status="Active".
    // Its own bus name and a visible/transparent pair identify the reminder.
    // Once confirmed, only track the cadence until the animation stops.
    if(m_owner!=signal.service() || !m_lastIcon.isValid() || m_lastIcon.elapsed()>1800)reset();
    m_owner=signal.service();m_lastIcon.start();
    if(m_reported)return;
    const quint64 serial=++m_serial;
    auto get=QDBusMessage::createMethodCall(m_owner,item,"org.freedesktop.DBus.Properties","Get");
    get<<sni<<QStringLiteral("IconPixmap");
    auto *read=new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(get,1000),this);
    connect(read,&QDBusPendingCallWatcher::finished,this,[this,read,serial]{
        const QDBusPendingReply<QDBusVariant> reply=*read;read->deleteLater();
        if(serial!=m_serial || reply.isError())return;
        const auto blank=blankPixmap(reply.value().variant());
        if(!blank){m_previousBlank.reset();return;}
        const bool changed=m_previousBlank && *m_previousBlank!=*blank;
        m_previousBlank=blank;
        if(changed){m_reported=true;emit reminder();}
    });
}
