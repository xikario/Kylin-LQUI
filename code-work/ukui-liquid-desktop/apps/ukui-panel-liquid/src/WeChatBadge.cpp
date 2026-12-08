#include "WeChatBadge.h"
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QElapsedTimer>
#include <QQueue>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>
#include <QVector>
#include <memory>

namespace {
const QString accessible=QStringLiteral("org.a11y.atspi.Accessible");
const QString root=QStringLiteral("/org/a11y/atspi/accessible/root");
struct Ref {QString owner,path;};
struct Reading {QString control;std::optional<qulonglong> count;};

QDBusMessage call(const QDBusConnection &bus,const Ref &ref,const QString &iface,
                  const QString &method,const QVariantList &args={}) {
    if(QThread::currentThread()->isInterruptionRequested())return {};
    auto msg=QDBusMessage::createMethodCall(ref.owner,ref.path,iface,method);
    msg.setAutoStartService(false);msg.setArguments(args);
    return bus.call(msg,QDBus::Block,300);
}

QVector<Ref> accessibleChildren(const QDBusConnection &bus,const Ref &ref) {
    const auto reply=call(bus,ref,accessible,"GetChildren");
    if(reply.signature()!="a(so)")return {};
    const auto array=reply.arguments().first().value<QDBusArgument>();
    QVector<Ref> out;
    array.beginArray();
    while(!array.atEnd() && out.size()<96) {
        QString owner;QDBusObjectPath path;
        array.beginStructure();array>>owner>>path;array.endStructure();
        if(owner.startsWith(':') && path.path()!="/org/a11y/atspi/null")out.append({owner,path.path()});
    }
    array.endArray();return out;
}
QString role(const QDBusConnection &bus,const Ref &node) {
    const auto reply=call(bus,node,accessible,"GetRoleName");
    return reply.signature()=="s"?reply.arguments().first().toString():QString();
}
std::optional<QString> accessibleProperty(const QDBusConnection &bus,const Ref &node,const QString &key) {
    const auto reply=call(bus,node,"org.freedesktop.DBus.Properties","Get",{accessible,key});
    if(reply.signature()!="v")return {};
    const auto value=reply.arguments().first().value<QDBusVariant>().variant();
    if(value.type()!=QVariant::String)return {};
    return value.toString().trimmed();
}
std::optional<qulonglong> parseCount(const QString &text) {
    if(text.isEmpty())return 0;
    static const QRegularExpression pattern(
        QStringLiteral(R"(^(\d{1,12})\s*(?:条新消息|條新訊息|條新消息|条未读消息|條未讀訊息|(?:new|unread) messages?)$)"),
        QRegularExpression::CaseInsensitiveOption);
    const auto match=pattern.match(text);
    if(match.hasMatch())return match.captured(1).toULongLong();
    return {};
}
}

// Synchronous IPC is confined to a worker thread. Cache the verified control;
// steady-state sampling is a single property read, with no list or chat traversal.
struct WeChatBadge::Reader : QObject {
    const QString connectionName=QUuid::createUuid().toString();
    std::unique_ptr<QDBusConnection> bus;
    Ref badge;
    QElapsedTimer retry;
    ~Reader() override {if(bus)QDBusConnection::disconnectFromBus(connectionName);}
    void reset(){badge={};retry.invalidate();}
    Ref findBadge(const Ref &app) {
        static const QSet<QString> shells={"application","frame","layered pane","panel","filler","splitter","tool bar","page tab list"};
        static const QSet<QString> buttons={"push button","toggle button","page tab","radio button"};
        static const QSet<QString> chats={"微信","wechat","聊天","chats"};
        static const QSet<QString> contacts={"通讯录","通訊錄","contacts"};
        QQueue<Ref> queue;queue.enqueue(app);
        QSet<QString> visited;
        QElapsedTimer budget;budget.start();
        while(!queue.isEmpty() && visited.size()<120 && budget.elapsed()<1800 && !QThread::currentThread()->isInterruptionRequested()) {
            const auto node=queue.dequeue();
            if(visited.contains(node.path))continue;
            visited.insert(node.path);
            const auto kind=role(*bus,node);
            if(!shells.contains(kind))continue;
            const auto items=accessibleChildren(*bus,node);
            // WeChat's sidebar groups the Chats and Contacts controls together.
            // Limit discovery to navigation containers; skip lists and their rows.
            if((kind=="tool bar" || kind=="page tab list") && items.size()>=2 &&
               items[0].owner==app.owner && items[1].owner==app.owner &&
               buttons.contains(role(*bus,items[0])) && buttons.contains(role(*bus,items[1])) &&
               contacts.contains(accessibleProperty(*bus,items[1],"Name").value_or(QString()).toLower()) &&
               chats.contains(accessibleProperty(*bus,items[0],"Name").value_or(QString()).toLower()))
                return items[0];
            for(const auto &child:items)if(child.owner==app.owner && queue.size()<120)queue.enqueue(child);
        }
        return {};
    }
    Reading read() {
        if(badge.path.isEmpty()) {
            if(retry.isValid() && retry.elapsed()<4500)return {};
            retry.start();
            if(!bus || !bus->isConnected()) {
                QDBusConnection::disconnectFromBus(connectionName);
                const auto addr=call(QDBusConnection::sessionBus(),{"org.a11y.Bus","/org/a11y/bus"},"org.a11y.Bus","GetAddress");
                if(addr.signature()!="s")return {};
                bus=std::make_unique<QDBusConnection>(QDBusConnection::connectToBus(addr.arguments().first().toString(),connectionName));
                if(!bus->isConnected())return {};
            }
            for(const auto &app:accessibleChildren(*bus,{"org.a11y.atspi.Registry",root})) {
                const auto name=accessibleProperty(*bus,app,"Name").value_or(QString()).toLower();
                if(name!="wechat" && name!="weixin" && name!=QStringLiteral("微信"))continue;
                badge=findBadge(app);
                if(!badge.path.isEmpty())break;
            }
            if(badge.path.isEmpty())return {};
        }
        const auto description=accessibleProperty(*bus,badge,"Description");
        if(!description){badge={};return {};}
        const auto count=parseCount(*description);
        if(!count){badge={};return {};}
        return {badge.owner+badge.path,count};
    }
};

WeChatBadge::WeChatBadge() {
    m_poll.setInterval(650);
    connect(&m_poll,&QTimer::timeout,this,&WeChatBadge::sample);
}
WeChatBadge::~WeChatBadge() {
    m_poll.stop();m_thread.requestInterruption();m_thread.quit();m_thread.wait();
}
void WeChatBadge::setRunning(bool running) {
    if(running==m_poll.isActive())return;
    if(!running) {
        m_poll.stop();++m_generation;m_count.reset();m_control.clear();
        QMetaObject::invokeMethod(m_reader,[reader=m_reader]{reader->reset();},Qt::QueuedConnection);
        return;
    }
    if(!m_reader) {
        m_reader=new Reader;
        m_reader->moveToThread(&m_thread);
        connect(&m_thread,&QThread::finished,m_reader,&QObject::deleteLater);
        m_thread.start();
    }
    m_poll.start();sample();
}
void WeChatBadge::resample(bool baselineOnly) {
    ++m_generation;
    if(baselineOnly){m_control.clear();m_count.reset();}
    sample();
}
void WeChatBadge::sample() {
    if(!m_poll.isActive() || m_busy)return;
    m_busy=true;
    const auto generation=m_generation;
    QMetaObject::invokeMethod(m_reader,[this,generation]{
        const auto reading=m_reader->read();
        QMetaObject::invokeMethod(this,[this,reading,generation]{
            m_busy=false;
            if(generation!=m_generation){sample();return;}
            const bool rise=m_control==reading.control && m_count && reading.count && *reading.count>*m_count;
            m_control=reading.control;m_count=reading.count;
            if(rise)emit increased();
        },Qt::QueuedConnection);
    },Qt::QueuedConnection);
}
