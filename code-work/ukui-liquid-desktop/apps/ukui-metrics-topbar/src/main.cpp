#include "StripFace.h"
#include "../../../shared/effects/EffectsPolicy.h"
#include <QApplication>
#include <QBuffer>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusContext>
#include <QSet>
#include <QFileSystemWatcher>
#include <QMenu>
#include <QContextMenuEvent>
#include <QProcess>
#include <QScreen>
#include <QDir>
#include <QTimer>
#include <QWindow>
#include <QStandardPaths>
#include <QSocketNotifier>
#include <xcb/xcb.h>
#include <cstdlib>
#include <cstring>
namespace {
const char *barService="org.kylin.Lqui.ResourceBar";
}
class ResourceBar final:public QWidget, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface","org.kylin.Lqui.ResourceBar")
public:
    ResourceBar():QWidget(nullptr,Qt::Tool|Qt::FramelessWindowHint|Qt::WindowStaysOnTopHint|Qt::WindowDoesNotAcceptFocus|Qt::NoDropShadowWindowHint){
        setAttribute(Qt::WA_TranslucentBackground);setAttribute(Qt::WA_ShowWithoutActivating);setAttribute(Qt::WA_X11NetWmWindowTypeDock);
        setWindowTitle("顶部资源条");setAccessibleName(windowTitle());setAutoFillBackground(false);
        redraw.setSingleShot(true);redraw.setInterval(100);
        connect(&redraw,&QTimer::timeout,this,&ResourceBar::backdrop);
        LquiEffects::onChanged(this,[this]{refreshMaterial();});
        auto *hub=ResourceHub::instance();
        connect(&hub->frames,&ResourceFrames::available,this,[this](const QJsonObject &v){sample=v;update();});
        auto bus=QDBusConnection::sessionBus();
        previewOwners=new QDBusServiceWatcher(this);
        previewOwners->setConnection(bus);
        previewOwners->setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
        connect(previewOwners,&QDBusServiceWatcher::serviceUnregistered,this,[this](const QString &sender){
            previewOwners->removeWatchedService(sender);visibility();
        });
        bus.registerObject("/ResourceBar",this,QDBusConnection::ExportScriptableInvokables|QDBusConnection::ExportScriptableSlots);
        bus.connect("org.ukui.fences","/ukuiFences","org.ukui.fences","ResourceBackdropChanged",this,SLOT(refreshMaterial()));
        auto *serviceWatch=new QDBusServiceWatcher("org.ukui.fences",bus,QDBusServiceWatcher::WatchForOwnerChange,this);
        connect(serviceWatch,&QDBusServiceWatcher::serviceOwnerChanged,this,[this]{refreshMaterial();});
        auto watchScreen=[this](QScreen *s){connect(s,&QScreen::geometryChanged,this,[this]{place();});};
        for(auto *s:qApp->screens())watchScreen(s);
        connect(qApp,&QGuiApplication::screenAdded,this,[=](QScreen *s){watchScreen(s);place();});
        connect(qApp,&QGuiApplication::screenRemoved,this,[this]{place();});
        connect(qApp,&QGuiApplication::primaryScreenChanged,this,[this]{place();});
        const QString dir=QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)+"/ukui";
        styleWatch.addPath(dir);stylePath=dir+"/liquid-panel.ini";styleWatch.addPath(stylePath);
        connect(&styleWatch,&QFileSystemWatcher::fileChanged,this,[this]{refreshMaterial();});
        connect(&styleWatch,&QFileSystemWatcher::directoryChanged,this,[this]{if(!styleWatch.files().contains(stylePath)&&styleWatch.addPath(stylePath))refreshMaterial();});
        if(QGuiApplication::platformName()=="xcb"){
            connection=xcb_connect(nullptr,nullptr);
            if(!xcb_connection_has_error(connection)){
                root=xcb_setup_roots_iterator(xcb_get_setup(connection)).data->root;
                auto atom=[this](const char *name){
                    auto *r=xcb_intern_atom_reply(connection,xcb_intern_atom(connection,false,std::strlen(name),name),nullptr);
                    xcb_atom_t a=r?r->atom:0;std::free(r);return a;
                };
                activeAtom=atom("_NET_ACTIVE_WINDOW");stateAtom=atom("_NET_WM_STATE");
                maxH=atom("_NET_WM_STATE_MAXIMIZED_HORZ");maxV=atom("_NET_WM_STATE_MAXIMIZED_VERT");full=atom("_NET_WM_STATE_FULLSCREEN");
                const uint32_t mask=XCB_EVENT_MASK_PROPERTY_CHANGE;xcb_change_window_attributes(connection,root,XCB_CW_EVENT_MASK,&mask);xcb_flush(connection);
                notify=new QSocketNotifier(xcb_get_file_descriptor(connection),QSocketNotifier::Read,this);
                connect(notify,&QSocketNotifier::activated,this,[this]{
                    if(xcb_connection_has_error(connection)){notify->setEnabled(false);return;}
                    bool update=false;
                    while(auto *event=xcb_poll_for_event(connection)){
                        const int type=event->response_type&127;
                        if(type==XCB_PROPERTY_NOTIFY){auto *p=reinterpret_cast<xcb_property_notify_event_t*>(event);
                            update|=(p->window==root&&p->atom==activeAtom)||(p->window==watched&&p->atom==stateAtom);}
                        if(type==XCB_CONFIGURE_NOTIFY)update|=reinterpret_cast<xcb_configure_notify_event_t*>(event)->window==watched;
                        if(type==XCB_DESTROY_NOTIFY)update|=reinterpret_cast<xcb_destroy_notify_event_t*>(event)->window==watched;
                        std::free(event);
                    }
                    if(update)visibility();
                });
            }
        }
        Reload();
    }
    ~ResourceBar(){ResourceHub::instance()->demand(this,0);if(notify)notify->setEnabled(false);if(connection)xcb_disconnect(connection);}
    Q_SCRIPTABLE void Reload(){options=StripOptions::load();if(!options.enabled){QTimer::singleShot(0,qApp,&QCoreApplication::quit);return;}place();}
    Q_SCRIPTABLE void Quit(){QTimer::singleShot(0,qApp,&QCoreApplication::quit);}
    Q_SCRIPTABLE bool CoverForPreview(bool cover){
        if(!calledFromDBus())return false;
        const QString sender=message().service();
        if(cover)previewOwners->addWatchedService(sender);
        else previewOwners->removeWatchedService(sender);
        visibility();
        return true;
    }
    Q_SCRIPTABLE bool Ready() const{return options.enabled;}
private slots:
    void refreshMaterial(){if(isVisible())redraw.start();}
private:
    void paintEvent(QPaintEvent *) override {QPainter p(this);face.paint(p,options,sample);}
    void contextMenuEvent(QContextMenuEvent *e) override {
        QMenu m;auto *settings=m.addAction("顶部资源条设置…");if(m.exec(e->globalPos())==settings)
            QProcess::startDetached(QDir::homePath()+"/.local/bin/kylin-lqui-settings",{"--page","fences:topbar"});
    }
    void place(){
        QScreen *screen=qApp->primaryScreen();for(auto *candidate:qApp->screens())if(candidate->name()==options.screen)screen=candidate;
        if(!screen)return;
        const auto area=StripFace::placement(options,screen->geometry());
        setFixedSize(area.size());move(area.topLeft());
        face.prepare({},size(),devicePixelRatioF(),options);
        visibility();refreshMaterial();
    }
    QVector<uint32_t> props(xcb_window_t window,xcb_atom_t atom,xcb_atom_t type) const {
        QVector<uint32_t> out;
        auto *r=xcb_get_property_reply(connection,xcb_get_property(connection,false,window,atom,type,0,64),nullptr);
        if(r && r->format==32){
            const auto *v=static_cast<const uint32_t*>(xcb_get_property_value(r));
            for(unsigned i=0;i<r->value_len;++i)out.append(v[i]);
        }
        std::free(r);return out;
    }
    void visibility(){
        bool conceal=false;
        if(notify && options.hideMaximized){
            const auto active=props(root,activeAtom,XCB_ATOM_WINDOW).value(0);
            if(active!=watched){
                uint32_t mask=0;
                if(watched && watched!=root)xcb_change_window_attributes(connection,watched,XCB_CW_EVENT_MASK,&mask);
                watched=(active && active!=root)?active:0;
                if(watched){
                    mask=XCB_EVENT_MASK_PROPERTY_CHANGE|XCB_EVENT_MASK_STRUCTURE_NOTIFY;
                    xcb_change_window_attributes(connection,watched,XCB_CW_EVENT_MASK,&mask);
                }
                xcb_flush(connection);
            }
            if(active && active!=winId()){
                const auto state=props(active,stateAtom,XCB_ATOM_ATOM);
                if(state.contains(full)||(state.contains(maxH)&&state.contains(maxV))){
                    auto *geo=xcb_get_geometry_reply(connection,xcb_get_geometry(connection,active),nullptr);
                    auto *pos=xcb_translate_coordinates_reply(connection,xcb_translate_coordinates(connection,active,root,0,0),nullptr);
                    if(geo&&pos){
                        auto *screen=QGuiApplication::screenAt(geometry().center());
                        if(screen){
                            const auto sr=screen->geometry();const qreal dp=screen->devicePixelRatio();
                            const QRect pixels(sr.topLeft(),QSize(qRound(sr.width()*dp),qRound(sr.height()*dp)));
                            conceal=pixels.contains(QRect(pos->dst_x,pos->dst_y,geo->width,geo->height).center());
                        }
                    }
                    std::free(geo);std::free(pos);
                }
            }
        }
        const bool show=options.enabled&&!conceal&&previewOwners->watchedServices().isEmpty();
        if(show!=isVisible()){setVisible(show);if(show)refreshMaterial();}
        ResourceHub::instance()->demand(this,show?options.channels:0);
    }
    void backdrop(){
        if(!isVisible())return;
        const int ticket=++materialRequest;
        auto m=QDBusMessage::createMethodCall("org.ukui.fences","/ukuiFences","org.ukui.fences","resourceBarBackdrop");
        m.setAutoStartService(false);const auto bounds=StripFace::backdropRect(geometry());
        m<<bounds.x()<<bounds.y()<<bounds.width()<<bounds.height()<<qRound(devicePixelRatioF()*100);
        auto *watch=new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m,1000),this);
        connect(watch,&QDBusPendingCallWatcher::finished,this,[this,ticket](QDBusPendingCallWatcher *w){
            const QDBusPendingReply<QByteArray> reply=*w;w->deleteLater();
            if(ticket!=materialRequest||!isVisible())return;
            QImage img;if(!reply.isError())img.loadFromData(reply.value(),"PNG");
            face.prepare(img,size(),devicePixelRatioF(),options);update();
        });
    }
    QDBusServiceWatcher *previewOwners=nullptr;
    StripOptions options;StripFace face;QJsonObject sample;QTimer redraw;QFileSystemWatcher styleWatch;QString stylePath;
    int materialRequest=0;xcb_connection_t *connection=nullptr;xcb_window_t root=0,watched=0;
    xcb_atom_t activeAtom=0,stateAtom=0,maxH=0,maxV=0,full=0;QSocketNotifier *notify=nullptr;
};
int main(int argc,char **argv){
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
    QApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    if(!StripOptions::load().enabled)return 0;
    auto bus=QDBusConnection::sessionBus();if(!bus.registerService(barService)){auto *iface=bus.interface();return iface&&iface->isServiceRegistered(barService).value()?0:1;}
    ResourceBar bar;return app.exec();
}
#include "main.moc"
