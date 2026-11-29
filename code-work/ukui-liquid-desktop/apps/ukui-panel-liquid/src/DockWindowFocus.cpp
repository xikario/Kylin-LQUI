#include "DockWindowFocus.h"
#include <QGuiApplication>
#include <QSocketNotifier>
#include <xcb/xcb.h>
#include <cstdlib>
#include <cstring>

struct DockWindowFocus::FocusConnection {
    xcb_connection_t *connection=nullptr,*events=nullptr;
    xcb_window_t root=XCB_WINDOW_NONE;
    xcb_atom_t activeWindow=XCB_ATOM_NONE,wmState=XCB_ATOM_NONE;
    xcb_atom_t stacking=0,currentDesktop=0,desktop=0,windowType=0,normal=0,dialog=0,netState=0,above=0,hidden=0,attention=0;
    FocusConnection() {
        int screen=0;
        connection=xcb_connect(nullptr,&screen);
        if(xcb_connection_has_error(connection))return;
        auto roots=xcb_setup_roots_iterator(xcb_get_setup(connection));
        while(screen-- && roots.rem)xcb_screen_next(&roots);
        if(!roots.rem)return;
        root=roots.data->root;
        auto atom=[this](const char *name) {
            auto *reply=xcb_intern_atom_reply(connection,xcb_intern_atom(connection,0,std::strlen(name),name),nullptr);
            const xcb_atom_t value=reply?reply->atom:xcb_atom_t(XCB_ATOM_NONE);
            std::free(reply);return value;
        };
        activeWindow=atom("_NET_ACTIVE_WINDOW");
        wmState=atom("WM_STATE");
        stacking=atom("_NET_CLIENT_LIST_STACKING");currentDesktop=atom("_NET_CURRENT_DESKTOP");
        desktop=atom("_NET_WM_DESKTOP");windowType=atom("_NET_WM_WINDOW_TYPE");
        normal=atom("_NET_WM_WINDOW_TYPE_NORMAL");dialog=atom("_NET_WM_WINDOW_TYPE_DIALOG");
        attention=atom("_NET_WM_STATE_DEMANDS_ATTENTION");netState=atom("_NET_WM_STATE");above=atom("_NET_WM_STATE_ABOVE");hidden=atom("_NET_WM_STATE_HIDDEN");
    }
    ~FocusConnection(){if(events)xcb_disconnect(events);if(connection)xcb_disconnect(connection);}
    QByteArray property(xcb_window_t w,xcb_atom_t atom,xcb_atom_t type,uint32_t limit=128) const {
        auto *reply=xcb_get_property_reply(connection,xcb_get_property(connection,0,w,atom,type,0,limit),nullptr);
        if(!reply)return {};
        const QByteArray value(static_cast<const char *>(xcb_get_property_value(reply)),xcb_get_property_value_length(reply));
        std::free(reply);
        return value;
    }
    QVector<uint32_t> words(xcb_window_t w,xcb_atom_t atom,xcb_atom_t type,uint32_t limit=128) const {
        const QByteArray bytes=property(w,atom,type,limit);
        QVector<uint32_t> values(bytes.size()/4);
        if(!values.isEmpty())std::memcpy(values.data(),bytes.constData(),values.size()*4);
        return values;
    }
    bool matches(xcb_window_t w,const QStringList &aliases,const QVector<qulonglong> &windows) const {
        if(windows.contains(w))return true;
        const auto classes=property(w,XCB_ATOM_WM_CLASS,XCB_ATOM_STRING).toLower().split('\0');
        for(const auto &name:classes)if(!name.isEmpty() && aliases.contains(QString::fromUtf8(name)))return true;
        return false;
    }
    xcb_window_t window(xcb_window_t w,xcb_atom_t atom) const {
        const QByteArray bytes=property(w,atom,XCB_ATOM_WINDOW);
        xcb_window_t id=XCB_WINDOW_NONE;
        if(bytes.size()==sizeof(id))std::memcpy(&id,bytes.constData(),sizeof(id));
        return id;
    }
};

DockWindowFocus::DockWindowFocus() {
    if(QGuiApplication::platformName()!="xcb")return;
    m_focus=std::make_unique<FocusConnection>();
    auto &x=*m_focus;
    if(!x.root || !x.activeWindow)return;
    // Synchronous focus/property reads on the query connection can drain
    // its socket before Qt signals readability. Keep event delivery separate.
    x.events=xcb_connect(nullptr,nullptr);
    if(xcb_connection_has_error(x.events))return;
    const uint32_t mask=XCB_EVENT_MASK_PROPERTY_CHANGE|XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY;
    xcb_change_window_attributes(x.events,x.root,XCB_CW_EVENT_MASK,&mask);
    xcb_flush(x.events);
    auto *notifier=new QSocketNotifier(xcb_get_file_descriptor(x.events),QSocketNotifier::Read,this);
    connect(notifier,&QSocketNotifier::activated,this,[this,notifier] {
        bool changed=false;
        while(auto *event=xcb_poll_for_event(m_focus->events)) {
            if((event->response_type&0x7f)==XCB_PROPERTY_NOTIFY) {
                const auto atom=reinterpret_cast<xcb_property_notify_event_t *>(event)->atom;
                changed|=atom==m_focus->activeWindow || atom==m_focus->stacking || atom==m_focus->currentDesktop;
            }
            if((event->response_type&0x7f)==XCB_CLIENT_MESSAGE) {
                const auto *msg=reinterpret_cast<const xcb_client_message_event_t *>(event);
                // A fresh ADD request can arrive while the state bit is already
                // set. UKUI's boolean property then has no change to report.
                if(msg->type==m_focus->netState && msg->format==32 && msg->data.data32[0]==1 &&
                   (msg->data.data32[1]==m_focus->attention || msg->data.data32[2]==m_focus->attention)) {
                    QStringList classes;
                    for(const auto &name:m_focus->property(msg->window,XCB_ATOM_WM_CLASS,XCB_ATOM_STRING).split('\0'))
                        if(!name.isEmpty())classes.append(QString::fromUtf8(name).toLower());
                    emit windowAttentionRequested(msg->window,classes);
                }
            }
            std::free(event);
        }
        if(xcb_connection_has_error(m_focus->events))notifier->setEnabled(false);
        if(changed)emit focusChanged();
    });
}
DockWindowFocus::~DockWindowFocus() {
    if(auto *notifier=findChild<QSocketNotifier *>())notifier->setEnabled(false);
}

bool DockWindowFocus::foreground(const QStringList &aliases,const QVector<qulonglong> &windows) const {
    if(!m_focus || !m_focus->root || !m_focus->activeWindow)return false;
    const auto &x=*m_focus;
    const auto active=x.window(x.root,x.activeWindow);
    auto w=active;
    for(int depth=0;w && w!=x.root && depth<8;++depth) {
        if(x.matches(w,aliases,windows))return x.words(w,x.wmState,x.wmState).value(0)!=3;
        w=x.window(w,XCB_ATOM_WM_TRANSIENT_FOR);
    }
    // Keep-above may leave the application visibly in front even with keyboard focus
    // in another application. The EWMH stacking list is bottom to top.
    const auto stack=x.words(x.root,x.stacking,XCB_ATOM_WINDOW,4096);
    const auto current=x.words(x.root,x.currentDesktop,XCB_ATOM_CARDINAL).value(0);
    for(auto it=stack.crbegin();it!=stack.crend() && *it!=active;++it) {
        w=*it;
        const auto types=x.words(w,x.windowType,XCB_ATOM_ATOM);
        if(!types.isEmpty() && !types.contains(x.normal) && !types.contains(x.dialog))continue;
        const auto workspace=x.words(w,x.desktop,XCB_ATOM_CARDINAL).value(0,current);
        if(workspace!=current && workspace!=0xffffffffU)continue;
        const auto state=x.words(w,x.netState,XCB_ATOM_ATOM);
        if(state.contains(x.hidden) || x.words(w,x.wmState,x.wmState).value(0)==3)continue;
        return state.contains(x.above) && x.matches(w,aliases,windows);
    }
    return false;
}
