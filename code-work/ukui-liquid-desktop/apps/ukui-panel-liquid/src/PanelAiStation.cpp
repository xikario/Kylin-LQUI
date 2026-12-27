#include "ResourceHub.h"
#include "PanelAiStation.h"
#include "CalendarPlacement.h"
#include "CalendarLauncher.h"
#include "LiquidPopup.h"
#include "../../../shared/icon-style/IconPolicy.h"
#include "../../../shared/effects/EffectsPolicy.h"
#include "ControlCenterLauncher.h"
#include "SettingsBridge.h"
#include <QKeyEvent>
#include <QBuffer>
#include "StationMetrics.h"
#include "ClaudeQuota.h"
#include "StartQilin.h"
#include "TaskbarPetLayout.h"
#include "TaskbarPetDailies.h"
#include "StartQilinScenes.h"
#include "../../../shared/desktop-launch/StartIconPreference.h"
#include <QFileSystemWatcher>
#include "StationDrop.h"
#include "PetEntry.h"
#include <QApplication>
#include <QAbstractNativeEventFilter>
#include <xcb/xcb.h>
#include <QAbstractButton>
#include <QBoxLayout>
#include <QGridLayout>
#include <QFontMetrics>
#include <QDateTime>
#include <QContextMenuEvent>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <functional>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QShowEvent>
#include <QHideEvent>
#include <QScreen>
#include <QWindow>
#include <QVariantAnimation>
#include <QMouseEvent>
#include <QSettings>
#include <QStandardPaths>
#include <QRandomGenerator>
#include <array>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QDate>
#include <QPointer>
#include <QToolTip>
#include <QUrl>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#undef FontChange
#undef None
#undef KeyPress
#undef KeyRelease
#undef FocusIn
#undef FocusOut
#include <algorithm>
#include <memory>
#include <QDynamicPropertyChangeEvent>
#include <QSet>
#include <QVector>
#include <dlfcn.h>

namespace {
const QString service="org.ukui.AiStationPanel";
QString launcher(){return qEnvironmentVariable("UKUI_AI_STATION_LAUNCHER",QDir::homePath()+"/.local/bin/liquid-cli");}
void *calendarSymbol(QWidget *widget,const char *name) {
    Dl_info info{};if(!widget||!dladdr(widget->metaObject(),&info)||!info.dli_fname)return nullptr;
    void *library=dlopen(info.dli_fname,RTLD_LAZY|RTLD_NOLOAD);if(!library)return nullptr;
    void *symbol=dlsym(library,name);dlclose(library);return symbol;
}
QWidget *scheduleCalendar(QWidget *item) {
    for(auto *p=item;p;p=p->parentWidget())if(p->inherits("LunarCalendarWidget"))return p;
    return nullptr;
}
QRect calendarTarget(QWidget *calendar) {
    return calendarDockTarget(calendar->size());
}
void positionCalendar(QWidget *calendar,const QPoint &position) {
    if(calendar->property("lquiCalendarCorrecting").toBool()||(calendar->pos()-position).manhattanLength()<=2)return;
    calendar->setProperty("lquiCalendarCorrecting",true);calendar->move(position);calendar->setProperty("lquiCalendarCorrecting",false);
}
class OrbAccent final : public QWidget {
public:
    explicit OrbAccent(QWidget *button):QWidget(button),button(button) {
        setObjectName("aiStationOrbAccent");setAttribute(Qt::WA_TransparentForMouseEvents);setAttribute(Qt::WA_TranslucentBackground);setFocusPolicy(Qt::NoFocus);hide();
        button->installEventFilter(this);motion.setDuration(420);motion.setStartValue(0.);motion.setEndValue(1.);
        connect(&motion,&QVariantAnimation::valueChanged,this,[this](const QVariant &value){
            progress=value.toReal();if(frame.elapsed()>=32||progress>=1){frame.restart();update();}
        });
        connect(&motion,&QVariantAnimation::finished,this,[this]{hide();setProperty("animating",false);});setProperty("animating",false);
    }
protected:
    bool eventFilter(QObject *,QEvent *event) override {
        if(button->property("petFaceActive").toBool()){
            if(motion.state()==QAbstractAnimation::Running){motion.stop();hide();setProperty("animating",false);}
            return false;
        }
        if(event->type()==QEvent::Enter)play(false);
        if(event->type()==QEvent::MouseButtonPress&&static_cast<QMouseEvent*>(event)->button()==Qt::LeftButton)play(true);
        if(event->type()==QEvent::DynamicPropertyChange&&static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName()=="liquidOrbPressFeedback")play(true);
        if(event->type()==QEvent::Resize)setGeometry(button->rect());
        if(event->type()==QEvent::Hide){motion.stop();hide();setProperty("animating",false);}
        return false;
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);const QPointF c=QRectF(rect()).center();const qreal radius=qMin(15.,height()/2.-6);
        const qreal alpha=(clicked?110:70)*(1-progress);
        p.setPen(QPen(QColor(166,234,255,qRound(alpha)),1.2));p.setBrush(Qt::NoBrush);p.drawEllipse(c,radius+2+progress*3,radius+2+progress*3);
        QPainterPath clip;clip.addEllipse(c,radius,radius);p.setClipPath(clip);
        const qreal x=c.x()-radius-12+progress*(radius*2+24);
        QLinearGradient sheen(QPointF(x-9,c.y()-16),QPointF(x+9,c.y()+16));
        sheen.setColorAt(0,Qt::transparent);sheen.setColorAt(.5,QColor(224,253,255,clicked?95:60));sheen.setColorAt(1,Qt::transparent);p.fillPath(clip,sheen);
    }
private:
    void play(bool click) {
        QSettings appearance(QDir::homePath()+"/.config/ukui/liquid-panel.ini",QSettings::IniFormat);
        if(LquiEffects::reducedMotion(appearance.value("appearance/reducedMotion",false).toBool())||!LquiEffects::decorativeFrames())return;
        clicked=click;motion.stop();progress=0;setGeometry(button->rect());show();raise();frame.start();setProperty("animating",true);motion.start();
    }
    QWidget *button;QVariantAnimation motion;QElapsedTimer frame;qreal progress=0;bool clicked=false;
};

void paintOrbSurface(QPainter &p,const QRectF &r,bool hovered) {
    const QPointF c=r.center();const qreal size=r.width();p.setRenderHint(QPainter::Antialiasing);
    const auto theme=LquiIcon::uniform()?LquiIcon::theme():LquiIcon::Theme::Color;const auto palette=LquiIcon::colors(theme);
    if(hovered){p.setPen(Qt::NoPen);p.setBrush(QColor(145,208,255,40));p.drawEllipse(r.adjusted(-3,-3,3,3));}
    QRadialGradient base(c-QPointF(5,6),size*.9);base.setColorAt(0,palette.orbTop);base.setColorAt(.32,palette.orbMiddle);base.setColorAt(.65,theme==LquiIcon::Theme::Color?QColor("#7c6ceb"):palette.orbMiddle.darker(115));base.setColorAt(1,palette.orbBottom);
    p.setPen(QPen(QColor(219,246,255,180),.8));p.setBrush(base);p.drawEllipse(r);
    p.save();QPainterPath clip;clip.addEllipse(r);p.setClipPath(clip);
    QRadialGradient glow(c+QPointF(7,5),size*.65);QColor light=palette.orbGlow;light.setAlpha(theme==LquiIcon::Theme::Mist?70:190);glow.setColorAt(0,light);light.setAlpha(0);glow.setColorAt(1,light);p.fillRect(r,glow);
    p.setPen(QPen(QColor(235,255,255,theme==LquiIcon::Theme::Mist?55:150),1.1));p.setBrush(Qt::NoBrush);p.drawArc(r.adjusted(4,3,-4,-3),35*16,120*16);p.restore();
}
// Only the part of an airborne sprite above the button is mapped onto the desktop.
// The native button paints the lower half and remains the sole interaction target.
class QilinFlightWindow final : public QWidget {
public:
    QilinFlightWindow():QWidget(nullptr,Qt::ToolTip|Qt::FramelessWindowHint|Qt::NoDropShadowWindowHint|
            Qt::WindowDoesNotAcceptFocus|Qt::WindowTransparentForInput|Qt::X11BypassWindowManagerHint) {
        setObjectName("qilinFlightWindow");setWindowTitle("Qilin flight");
        setAttribute(Qt::WA_TranslucentBackground);setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TransparentForMouseEvents);setAttribute(Qt::WA_QuitOnClose,false);
        setFocusPolicy(Qt::NoFocus);
    }
    void present(const QPixmap &frame,const QRectF &desktopTarget,const QRect &band){
        sprite=frame;target=desktopTarget.translated(-band.topLeft());
        if(geometry()!=band)setGeometry(band);
        if(!isVisible())show();
        update();
    }
protected:
    void paintEvent(QPaintEvent *) override{
        QPainter p(this);p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(rect(),Qt::transparent);p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawPixmap(target,sprite,QRectF(sprite.rect()));
    }
private:
    QPixmap sprite;
    QRectF target;
};

bool flightCompositorAvailable(){
    if(QGuiApplication::platformName()!="xcb")return false;
    Display *display=XOpenDisplay(nullptr);
    if(!display)return false;
    const QByteArray name="_NET_WM_CM_S"+QByteArray::number(DefaultScreen(display));
    const Atom atom=XInternAtom(display,name.constData(),True);
    const bool available=atom && XGetSelectionOwner(display,atom)!=0;
    XCloseDisplay(display);return available;
}

class StartOrbFace final : public QObject {
public:
    explicit StartOrbFace(QWidget *widget):QObject(widget),button(widget) {
        setObjectName("lquiStartOrbFace");
        button->setCursor(Qt::PointingHandCursor);
        button->setAutoFillBackground(false);
        button->setProperty("doNotAnimate",true);
        button->setProperty("useIconHighlightEffect",false);
        glyph.addPolygon(art.silhouette());glyph.closeSubpath();
        frameTimer.setParent(this);frameTimer.setObjectName("qilinGestureFrame");
        waitTimer.setParent(this);waitTimer.setObjectName("qilinIdleWait");
        frameTimer.setSingleShot(true);waitTimer.setSingleShot(true);
        waitTimer.setTimerType(Qt::VeryCoarseTimer);
        connect(&frameTimer,&QTimer::timeout,this,[this]{
            const auto timing=StartQilin::timing(active);
            if(++frame>=timing.frames){rest();return;}
            paintFrame();
        });
        connect(&waitTimer,&QTimer::timeout,this,[this]{play(false);});
        const QString path=StartIconPreference::path();
        for(const auto &file:{path,panelPath()}){
            const auto dir=QFileInfo(file).absolutePath();
            if(QDir().mkpath(dir))watch.addPath(dir);
        }
        connect(&watch,&QFileSystemWatcher::directoryChanged,this,[this]{reload();});
        connect(&watch,&QFileSystemWatcher::fileChanged,this,[this]{reload();});
        LquiEffects::onChanged(this,[this]{reload();});
        button->installEventFilter(this);
        reload();
    }
protected:
    bool eventFilter(QObject *,QEvent *e) override {
        switch(e->type()){
        case QEvent::Enter:play(true);button->update();break;
        case QEvent::Leave:if(greeting&&!jumpLaunched)rest();button->update();break;
        case QEvent::Show:schedule();break;
        case QEvent::Hide:rest(false);break;
        case QEvent::MouseButtonPress:rest(false);break;
        case QEvent::MouseButtonRelease:schedule();break;
        case QEvent::DynamicPropertyChange:
            if(static_cast<QDynamicPropertyChangeEvent*>(e)->propertyName()=="liquidOrbPressFeedback")rest();
            break;
        case QEvent::FocusIn:case QEvent::FocusOut:button->update();break;
        case QEvent::Paint:paint();return true;
        default:break;
        }
        return false;
    }
private:
    static QString panelPath(){return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)+"/ukui/liquid-panel.ini";}
    void reload(){
        const auto path=StartIconPreference::path();
        for(const auto &file:{path,panelPath()})
            if(QFileInfo::exists(file)&&!watch.files().contains(file))watch.addPath(file);
        const bool pet=StartIconPreference::pet(QSettings(path,QSettings::IniFormat));
        const bool reduced=LquiEffects::reducedMotion(QSettings(panelPath(),QSettings::IniFormat).value("appearance/reducedMotion",false).toBool());
        if(initialized&&pet==petMode&&reduced==reduceMotion)return;
        initialized=true;petMode=pet;reduceMotion=reduced;
        button->setProperty("petFaceActive",petMode);
        if(petMode&&idle.isNull())idle=art.render(StartQilin::Rest,0);
        rest();
    }
    void schedule(){
        if(petMode&&!reduceMotion&&button->isVisible()&&active==StartQilin::Rest&&!waitTimer.isActive())
            waitTimer.start(QRandomGenerator::global()->bounded(18000,38001));
    }
    void rest(bool rearm=true){
        frameTimer.stop();waitTimer.stop();active=StartQilin::Rest;greeting=false;jumpLaunched=false;
        if(flightWindow)flightWindow->hide();
        button->update();
        if(rearm)schedule();
    }
    StartQilin::Move choose(){
        if(next==order.size()){
            auto &random=*QRandomGenerator::global();
            std::shuffle(order.begin(),order.end(),random);
            if(order.front()==last)std::swap(order.front(),order.back());
            next=0;
        }
        last=order[next++];return last;
    }
    void play(bool hover){
        if(!petMode||reduceMotion||!button->isVisible())return;
        if(QApplication::mouseButtons()!=Qt::NoButton||QApplication::activePopupWidget()){schedule();return;}
        if(active!=StartQilin::Rest&&(!hover||greeting||jumpLaunched))return;
        waitTimer.stop();active=choose();greeting=hover;frame=0;checkedCompositor=false;
        paintFrame();
    }
    QRectF frameTarget(const QPixmap &sprite) const {
        QRectF target=StartQilin::targetRect(button->rect());
        if(sprite.height()>sprite.width())target.setTop(target.top()-target.height());
        return target;
    }
    void paintFrame(){
        const auto timing=StartQilin::timing(active);
        const qreal t=(frame+1.)/(timing.frames+1.);
        qreal lift=StartQilinScenes::flightLift(active,t);
        QRectF desktopTarget;
        QRect band;
        if(lift>0){
            jumpLaunched=true;
            if(!checkedCompositor){canComposite=flightCompositorAvailable();checkedCompositor=true;}
            const QPoint origin=button->mapToGlobal(QPoint());
            const auto *screen=QGuiApplication::screenAt(button->mapToGlobal(button->rect().center()));
            desktopTarget=StartQilin::targetRect(button->rect()).translated(origin);
            desktopTarget.setTop(desktopTarget.top()-desktopTarget.height());
            band=desktopTarget.toAlignedRect();band.setBottom(origin.y()-1);
            if(!canComposite||!screen||band.isEmpty()||!screen->geometry().contains(band))lift=0;
        }
        current=art.render(active,t,lift);
        if(lift>0){
            if(!flightWindow)flightWindow=std::make_unique<QilinFlightWindow>();
            flightWindow->present(current,desktopTarget,band);
        }else if(flightWindow)flightWindow->hide();
        frameTimer.start(timing.delayAfter(frame));button->update();
    }
    void paint() const {
        QPainter p(button);
        const QPointF center=QRectF(button->rect()).center();
        if(petMode){
            const QPixmap &sprite=active==StartQilin::Rest?idle:current;
            p.setRenderHint(QPainter::SmoothPixmapTransform);p.drawPixmap(frameTarget(sprite),sprite,QRectF(sprite.rect()));
            return;
        }
        const qreal diameter=qMin(30,button->height()-8);
        QRectF face(0,0,diameter,diameter);face.moveCenter(center);
        paintOrbSurface(p,face,button->underMouse()||button->hasFocus());
        if(!art.silhouette().isEmpty()){
            const QRectF bounds=glyph.boundingRect();const qreal scale=diameter*.68/qMax(bounds.width(),bounds.height());
            p.translate(center);p.scale(scale,scale);p.translate(-bounds.center());
            p.fillPath(glyph,QColor("#effcff"));
        } else {
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            p.drawPixmap(face.adjusted(3,3,-3,-3),QIcon::fromTheme("kylin-startmenu").pixmap(128,128),QRectF(0,0,128,128));
        }
    }
    QWidget *button;
    StartQilin art;
    QPainterPath glyph;
    QPixmap idle,current;
    std::unique_ptr<QilinFlightWindow> flightWindow;
    bool checkedCompositor=false,canComposite=false,jumpLaunched=false;
    QTimer frameTimer,waitTimer;
    QFileSystemWatcher watch;
    bool initialized=false,petMode=false,reduceMotion=false,greeting=false;
    StartQilin::Move active=StartQilin::Rest,last=StartQilin::Rest;
    std::array<StartQilin::Move,StartQilin::Count-1> order{{
        StartQilin::Roar,StartQilin::Tail,StartQilin::Leap,StartQilin::Bow,StartQilin::Listen,
        StartQilin::Stamp,StartQilin::Stretch,StartQilin::Trot,StartQilin::Blink,
        StartQilin::CloudRide,StartQilin::MistStep,StartQilin::Star,StartQilin::Ripple,StartQilin::Flame,
        StartQilin::Rain,StartQilin::Ball,StartQilin::Flip,StartQilin::RibbonSpin,
        StartQilin::DoubleBounce,StartQilin::Kickflip
    }};
    size_t next=order.size();
    int frame=0;
};
class Orb final : public QAbstractButton, public QAbstractNativeEventFilter {
    QFileSystemWatcher petWatch;QString watchedPetPath;
    enum class Launch { Open, Toggle, Settings };
public:
    explicit Orb(QWidget *parent):QAbstractButton(parent) {
        setObjectName("aiStationOrb");setAccessibleName("AI小站");setToolTip("AI小站 · 右键截图与设置");
        setCursor(Qt::PointingHandCursor);setFocusPolicy(Qt::StrongFocus);setFixedSize(44,44);
        setAcceptDrops(true);
        if(QGuiApplication::platformName()=="xcb") {
            dropDisplay=XOpenDisplay(nullptr);
            if(dropDisplay){positionAtom=XInternAtom(dropDisplay,"XdndPosition",False);copyAtom=XInternAtom(dropDisplay,"XdndActionCopy",False);qApp->installNativeEventFilter(this);}
        }
        new OrbAccent(this);
        greetingEnd.setParent(this);greetingEnd.setObjectName("petGreetingEnd");
        greetingEnd.setSingleShot(true);
        connect(&greetingEnd,&QTimer::timeout,this,[this]{showGreetingStep(greetingStep+1);});
        idleWait.setParent(this);idleWait.setObjectName("rightPetIdleWait");
        idleWait.setSingleShot(true);idleWait.setTimerType(Qt::VeryCoarseTimer);
        connect(&idleWait,&QTimer::timeout,this,[this]{
            const auto role=petId;
            refreshPet();
            if(role!=petId||!idleAllowed())return;
            if(!QApplication::activePopupWidget()&&QApplication::mouseButtons()==Qt::NoButton)beginGreeting(true);
        });
        connect(&petWatch,&QFileSystemWatcher::fileChanged,this,[this]{refreshPet();});
        connect(&petWatch,&QFileSystemWatcher::directoryChanged,this,[this]{
            if(!petWatch.files().contains(PetEntry::path()))refreshPet();
        });
        refreshPet();
        singleClick.setSingleShot(true);
        connect(&singleClick,&QTimer::timeout,this,[this]{
            refreshPet();if(petId.isEmpty())return;
            togglePetEntry();
        });
        connect(this,&QAbstractButton::clicked,this,[this]{
            refreshPet();
            if(petId.isEmpty()){launch(Launch::Toggle);return;}
            singleClick.start(QApplication::doubleClickInterval());
        });
    }
    void refreshPet() {
        const auto path=PetEntry::path();
        if(path!=watchedPetPath){
            if(!petWatch.files().isEmpty())petWatch.removePaths(petWatch.files());
            if(!petWatch.directories().isEmpty())petWatch.removePaths(petWatch.directories());
            watchedPetPath=path;
            const auto dir=QFileInfo(path).absolutePath();
            if(QDir().mkpath(dir))petWatch.addPath(dir);
        }
        if(!petWatch.files().contains(path)&&QFileInfo::exists(path))petWatch.addPath(path);
        QSettings cfg(PetEntry::path(),QSettings::IniFormat);
        const QString next=PetEntry::activeCharacter(cfg);
        idleEnabled=cfg.value(PetEntry::idleMotionKey,false).toBool();
        if(next!=petId){
            idleWait.stop();petId=next;
            dailies=TaskbarPetDailies();
            const QString avatar=PetEntry::icon(next);
            petFace=avatar.isEmpty()?QPixmap():QPixmap(avatar);
            loadGreeting(avatar);
            setProperty("petFaceActive",!petFace.isNull());
            const QString name=next.isEmpty()?"AI小站":PetEntry::label(next);
            setAccessibleName(name);setToolTip(next.isEmpty()?QStringLiteral("AI小站 · 右键截图与设置"):QString());update();
        }
        syncIdle();
    }
    bool aiPetServiceRegistered() const {
        auto *iface=QDBusConnection::sessionBus().interface();
        if(!iface)return false;
        const QDBusReply<bool> registered=iface->isServiceRegistered(QStringLiteral("org.ukui.AiPet"));
        return registered.isValid()&&registered.value();
    }
    void launchPet() {
        if(QProcess::startDetached(QStringLiteral("gtk-launch"),{QStringLiteral("kylin-ai-pet")}))
            return;
        notify("无法启动 AI 宠物");
    }
    void togglePetEntry() {
        refreshPet();
        if(petId.isEmpty())return;
        const int action=++petActionId;
        // Single click toggles the desktop pet body. Chat is double-click only.
        if(!aiPetServiceRegistered()) {
            launchPet();
            return;
        }
        auto call=QDBusMessage::createMethodCall("org.ukui.AiPet","/Pet","org.ukui.AiPet","Toggle");
        call.setAutoStartService(false);
        auto *watcher=new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call,1000),this);
        connect(watcher,&QDBusPendingCallWatcher::finished,this,[this,action](QDBusPendingCallWatcher *w){
            const QDBusPendingReply<> reply=*w;w->deleteLater();
            if(action!=petActionId)return;
            if(!reply.isError())return;
            const auto error=reply.error().name();
            if(error=="org.freedesktop.DBus.Error.ServiceUnknown"||error=="org.freedesktop.DBus.Error.NameHasNoOwner"||error=="org.freedesktop.DBus.Error.UnknownObject")
                launchPet();
        });
    }
    void petChat(const QString &id) {
        const QRect anchor(mapToGlobal(QPoint()),size());
        auto call=QDBusMessage::createMethodCall("org.ukui.LiquidCli","/Cli","org.ukui.LiquidCli","PetChatAt");
        call.setArguments({id,anchor.x(),anchor.y(),anchor.width(),anchor.height()});
        auto *watcher=new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call,1200),this);
        connect(watcher,&QDBusPendingCallWatcher::finished,this,[this,id,anchor](QDBusPendingCallWatcher *w){
            const QDBusPendingReply<> reply=*w;w->deleteLater();
            if(!reply.isError())return;
            if(reply.error().name()=="org.freedesktop.DBus.Error.ServiceUnknown"||reply.error().name()=="org.freedesktop.DBus.Error.NameHasNoOwner"){
                const QString a=QString("%1,%2,%3,%4").arg(anchor.x()).arg(anchor.y()).arg(anchor.width()).arg(anchor.height());
                QProcess::startDetached(launcher(),{"--pet-chat",id,"--anchor",a});
            }else notify("无法打开宠物对话");
        });
    }
    void petDropMenu(const QString &manifest,const QPoint &point) { showDropMenu(manifest,QRect(point,QSize(1,1))); }
    ~Orb() override {if(dropDisplay){qApp->removeNativeEventFilter(this);XCloseDisplay(dropDisplay);}}
    bool nativeEventFilter(const QByteArray &type,void *message,long *) override {
        if(!dropDisplay||type!="xcb_generic_event_t"||!isVisible())return false;
        auto *generic=static_cast<xcb_generic_event_t*>(message);
        if((generic->response_type&127)!=XCB_CLIENT_MESSAGE)return false;
        auto *event=reinterpret_cast<xcb_client_message_event_t*>(generic);
        if(event->format!=32||event->type!=positionAtom||event->window!=effectiveWinId())return false;
        if(!QRect(mapToGlobal(QPoint()),size()).contains(QCursor::pos()))return false;
        // Qt 5.12.8 sources omit XdndActionList and receivers only expose the
        // proposed Move. This reference-only target requests Copy, as its
        // XdndStatus response must never authorize source-side deletion.
        // Scope is the orb's hit area; normal panel/file-manager DnD is intact.
        event->data.data32[4]=copyAtom;
        return false;
    }
protected:
    void mouseDoubleClickEvent(QMouseEvent *e) override {
        refreshPet();
        if(e->button()==Qt::LeftButton&&!petId.isEmpty()){
            singleClick.stop();++petActionId;skipRelease=true;setDown(false);petChat(petId);e->accept();return;
        }
        QAbstractButton::mouseDoubleClickEvent(e);
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        if(skipRelease&&e->button()==Qt::LeftButton){skipRelease=false;setDown(false);e->accept();return;}
        QAbstractButton::mouseReleaseEvent(e);
    }
    void dragEnterEvent(QDragEnterEvent *event) override {if((event->possibleActions()&Qt::CopyAction)&&StationDrop::accepts(event->mimeData())){setDragOver(true);event->setDropAction(Qt::CopyAction);event->accept();}}
    void dragMoveEvent(QDragMoveEvent *event) override {if((event->possibleActions()&Qt::CopyAction)&&StationDrop::accepts(event->mimeData())){event->setDropAction(Qt::CopyAction);event->accept();}}
    void dragLeaveEvent(QDragLeaveEvent *event) override {setDragOver(false);event->accept();}
    void dropEvent(QDropEvent *event) override {
        if(!(event->possibleActions()&Qt::CopyAction)){event->ignore();return;}
        setDragOver(false);QString error;const auto manifest=StationDrop::prepare(event->mimeData(),&error);
        if(manifest.isEmpty()){if(!error.isEmpty())notify(error);event->ignore();return;}
        event->setDropAction(Qt::CopyAction);event->accept();
        // The drag source is still waiting for this event to return.
        QTimer::singleShot(0,this,[this,manifest]{showDropMenu(manifest);});
    }
    void enterEvent(QEvent *e) override {
        refreshPet();
        if(!hoverSteps.isEmpty()&&!dragOver&&QApplication::mouseButtons()==Qt::NoButton
            &&!LiquidPopup::theme().reducedMotion&&!LquiEffects::reducedMotion())
            beginGreeting(false);
        else update();
        QAbstractButton::enterEvent(e);
    }
    void leaveEvent(QEvent *e) override {
        // Daily clips start on a neutral pose. Let a quick pass still show the action.
        if(!automatic&&dailyRow<0)finishGreeting();
        QAbstractButton::leaveEvent(e);
    }
    void showEvent(QShowEvent *e) override {
        QAbstractButton::showEvent(e);syncIdle();
    }
    void hideEvent(QHideEvent *e) override {
        idleWait.stop();clearGreeting();
        QAbstractButton::hideEvent(e);
    }
    void contextMenuEvent(QContextMenuEvent *e) override {
        auto *m=new QMenu(this);m->setAttribute(Qt::WA_DeleteOnClose);
        refreshPet();
        const QString title=petId.isEmpty()?QStringLiteral("打开 AI小站"):QStringLiteral("和%1聊天").arg(PetEntry::label(petId));
        m->addAction(title,this,[this]{launch(Launch::Open);})->setObjectName("aiStationOpenChat");
        m->addAction(petId.isEmpty()?QStringLiteral("AI小站设置…"):QStringLiteral("任务栏 AI 助手设置…"),this,[this]{launch(Launch::Settings);});
        m->addSeparator();
        auto addCapture=[this,m](const QString &label,const QString &name,int delay){
            auto *action=m->addAction(label,m,[this,m,delay]{
                m->close();
                // Give the compositor time to remove the menu in the quick path.
                QTimer::singleShot(delay,Qt::PreciseTimer,this,&Orb::launchCapture);
            });
            action->setObjectName(name);
        };
        addCapture("现在截图","aiStationCaptureNow",250);
        addCapture("延时 3 秒截图","aiStationCaptureDelayed",3000);
        m->popup(e->globalPos());
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const qreal size=qMin(30,height()-6);const QPointF c(width()/2.,height()/2.);
        const QRectF r=petFace.isNull()?QRectF(c.x()-size/2,c.y()-size/2,size,size):TaskbarPetLayout::portrait(rect());
        if(!petFace.isNull()) {
            p.save();p.setClipPath(TaskbarPetLayout::bust(r));
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            if(dailyRow>=0)dailies.paint(p,r,dailyRow,greetingFrame);
            else if(greetingFrame>=0) {
                const int side=greetingStrip.height();
                p.drawPixmap(r,greetingStrip,QRectF(greetingFrame*side,0,side,side));
            } else p.drawPixmap(r,petFace,QRectF(petFace.rect()));
            p.restore();
        } else paintOrbSurface(p,r,underMouse()||hasFocus());
        if(dragOver){p.setBrush(Qt::NoBrush);p.setPen(QPen(QColor("#a0f3db"),1.6));p.drawEllipse(r.adjusted(-3,-3,3,3));}
        QFont font=p.font();font.setPixelSize(10);font.setBold(true);p.setFont(font);
        p.setPen(isDown()?QColor("#dcf5ff"):QColor(Qt::white));
        if(petFace.isNull())p.drawText(r,Qt::AlignCenter,"AI");
        if(dragOver) {
            // "+" badge: the orb will take what is being dragged.
            const qreal badge=7.;const QPointF at(r.right()-1,r.bottom()-1);
            p.setPen(QPen(QColor(10,60,45,170),1.));p.setBrush(QColor("#38d39f"));p.drawEllipse(at,badge,badge);
            p.setPen(QPen(Qt::white,1.8,Qt::SolidLine,Qt::RoundCap));
            p.drawLine(at-QPointF(3.6,0),at+QPointF(3.6,0));p.drawLine(at-QPointF(0,3.6),at+QPointF(0,3.6));
        }
    }
private:
    QTimer singleClick;bool skipRelease=false;int petActionId=0;
    QTimer greetingEnd,idleWait;
    QString petId;
    QPixmap petFace,greetingStrip;
    struct Step {int frame,ms;};
    QVector<Step> hoverSteps,idleSteps;
    TaskbarPetDailies dailies;
    int dailyRow=-1;
    int greetingStep=-1,greetingFrame=-1;
    bool automatic=false,idleEnabled=false;

    // Hover and idle playback share the selected role's already-decoded strip.
    void loadGreeting(const QString &avatar) {
        clearGreeting();
        hoverSteps.clear();idleSteps.clear();greetingStrip=QPixmap();
        if(petFace.isNull())return;
        const QDir dir=QFileInfo(avatar).dir();
        QFile file(dir.filePath("../greetings.json"));
        if(!file.open(QIODevice::ReadOnly))return;
        const auto role=QJsonDocument::fromJson(file.readAll()).object().value(petId).toObject();
        const QString image=role.value("file").toString();
        const auto holds=role.value("holdMs").toArray();
        if(image.isEmpty()||QFileInfo(image).fileName()!=image||holds.isEmpty())return;
        QVector<int> delays;
        for(const auto &value:holds) {
            const int ms=value.toInt();
            if(ms<=0)return;
            delays.append(ms);
        }
        const QPixmap strip(dir.filePath(image));
        if(strip.isNull()||strip.width()!=qint64(strip.height())*delays.size())return;
        greetingStrip=strip;
        for(int i=0;i<delays.size();++i){
            hoverSteps.append({i,delays[i]});
            idleSteps.append({i,delays[i]+delays[i]/2});
        }
        if(petId=="gpt"&&delays.size()==1){
            idleSteps.append({-1,245}); // open between the two blinks
            idleSteps.append({0,165});
        }
    }
    bool idleAllowed() const{
        return idleEnabled&&isVisible()&&!dragOver&&!idleSteps.isEmpty()
                &&!LiquidPopup::theme().reducedMotion&&!LquiEffects::reducedMotion();
    }
    void clearGreeting(){
        greetingEnd.stop();greetingStep=greetingFrame=dailyRow=-1;automatic=false;
    }
    void syncIdle(){
        if(!idleAllowed()){
            idleWait.stop();if(automatic){clearGreeting();update();}
        }else if(greetingStep<0&&!idleWait.isActive()){
            idleWait.start(QRandomGenerator::global()->bounded(18000,38001));
        }
    }
    void finishGreeting(){clearGreeting();update();syncIdle();}
    void beginGreeting(bool idle){
        idleWait.stop();automatic=idle;
        if(!dailies.attempted)dailies.load(PetEntry::icon(petId),petId);
        dailyRow=dailies.choose();
        showGreetingStep(0);
    }
    void showGreetingStep(int index){
        if(dailyRow>=0){
            const auto &holds=dailies.holds(dailyRow);
            if(index>=holds.size()){finishGreeting();return;}
            greetingStep=greetingFrame=index;greetingEnd.start(holds[index]);update();return;
        }
        const auto &steps=automatic?idleSteps:hoverSteps;
        if(index>=steps.size()){finishGreeting();return;}
        greetingStep=index;greetingFrame=steps[index].frame;greetingEnd.start(steps[index].ms);
        update();
    }
    void setDragOver(bool on){if(dragOver==on)return;dragOver=on;setProperty("dropHint",on);syncIdle();update();}
    void notify(const QString &text) {
        setToolTip(text);QToolTip::showText(mapToGlobal(QPoint(width()/2,0)),text,this);
        QTimer::singleShot(4000,this,[this]{setToolTip(petId.isEmpty()?QStringLiteral("AI小站 · 右键截图与设置"):QString());});
    }
    // Quick actions for what was just dropped, shown at the orb.
    void showDropMenu(const QString &manifest,const QRect &petAnchor={}) {
        for(auto *old:findChildren<QMenu*>("aiStationDropMenu"))old->close();
        const auto payload=StationDrop::read(manifest);if(payload.isEmpty())return;
        auto *menu=new QMenu(this);menu->setObjectName("aiStationDropMenu");menu->setAttribute(Qt::WA_DeleteOnClose);
        auto chosen=std::make_shared<bool>(false);
        for(const auto &action:StationDrop::actions(payload)) {
            if(action.id=="insert")menu->addSeparator();
            auto *item=menu->addAction(action.label);item->setObjectName("aiStationDrop_"+action.id);
            connect(item,&QAction::triggered,this,[this,menu,chosen,manifest,payload,id=action.id]{
                *chosen=true;menu->close();runDropAction(id,manifest,payload);
            });
        }
        connect(menu,&QMenu::aboutToHide,this,[chosen,manifest]{
            // A click on an item hides the menu before it triggers; decide after.
            QTimer::singleShot(0,[chosen,manifest]{if(!*chosen)StationDrop::discard(manifest);});
        });
        menu->ensurePolished();const QSize size=menu->sizeHint();
        const QRect orb=petAnchor.isValid()?petAnchor:QRect(mapToGlobal(QPoint()),this->size());
        const QScreen *screen=QGuiApplication::screenAt(orb.center());const QRect area=screen?screen->availableGeometry():QRect(orb.center()-QPoint(2000,2000),QSize(4000,4000));
        int y=orb.top()-size.height()-8;if(y<area.top())y=orb.bottom()+8;
        const int x=qBound(area.left(),orb.center().x()-size.width()/2,qMax(area.left(),area.right()-size.width()));
        menu->popup(QPoint(x,y));
    }
    void runDropAction(const QString &id,const QString &manifest,const QJsonObject &payload) {
        const QRect anchor(mapToGlobal(QPoint()),size());
        if(id=="todo"){addTodo(payload);StationDrop::discard(manifest);return;}
        sendDrop(manifest,anchor,0,id=="insert"?QString():id);
    }
    // Personal todos live in the calendar's own store; reuse its validated writer.
    void addTodo(QJsonObject payload) {
        const QString title=StationDrop::todoTitle(payload);
        if(title.isEmpty()){notify("没有可加入待办的文字");return;}
        const QString dir=qEnvironmentVariable("LQUI_CALENDAR_DIR",QDir::homePath()+"/.local/lib/ukui-panel-liquid/calendar");
        const QString helper=dir+"/drop_todo.py";
        if(!QFileInfo::exists(helper)){notify("未找到待办日期组件");return;}
        payload.insert("title",title);
        auto *process=new QProcess(this);
        connect(process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this,process](int code,QProcess::ExitStatus status){
            process->deleteLater();
            if(status!=QProcess::NormalExit||code!=0){notify("加入待办失败，请重试");return;}
            const auto result=QJsonDocument::fromJson(process->readAllStandardOutput()).object();
            if(result.contains("date")&&result.value("date").isNull())return;  // User cancelled the date picker.
            const QDate date=QDate::fromString(result.value("date").toString(),Qt::ISODate);
            if(!date.isValid()){notify("无法确认待办保存结果，请查看日历");return;}
            notify("已加入 "+date.toString("yyyy年M月d日")+" 的待办");
        });
        connect(process,&QProcess::errorOccurred,this,[this,process](QProcess::ProcessError error){
            if(error==QProcess::FailedToStart){process->deleteLater();notify("无法启动待办组件");}
        });
        process->start("/usr/bin/python3",{"-I",helper});
        process->write(QJsonDocument(payload).toJson(QJsonDocument::Compact));
        process->closeWriteChannel();
    }
    Display *dropDisplay=nullptr;Atom positionAtom=0,copyAtom=0;
    bool launching=false,dragOver=false;
    void launchCapture(){
        const QRect anchor(mapToGlobal(QPoint()),size());
        auto call=QDBusMessage::createMethodCall("org.ukui.LiquidCli","/Cli","org.ukui.LiquidCli","CaptureAt");
        call.setArguments({anchor.x(),anchor.y(),anchor.width(),anchor.height()});
        auto *request=new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call,1200),this);
        connect(request,&QDBusPendingCallWatcher::finished,this,[this,anchor](QDBusPendingCallWatcher *w){
            const QDBusPendingReply<> reply=*w;w->deleteLater();
            if(!reply.isError())return;
            const auto name=reply.error().name();
            if(name!="org.freedesktop.DBus.Error.ServiceUnknown"&&name!="org.freedesktop.DBus.Error.NameHasNoOwner")return;
            const QString a=QString("%1,%2,%3,%4").arg(anchor.x()).arg(anchor.y()).arg(anchor.width()).arg(anchor.height());
            if(!QProcess::startDetached(launcher(),{"--capture","--anchor",a}))setToolTip("无法打开 AI小站截图");
        });
    }
    void sendDrop(const QString &manifest,const QRect &anchor,int attempt=0,const QString &action=QString()) {
        if(!QFileInfo::exists(manifest))return;
        auto call=QDBusMessage::createMethodCall("org.ukui.LiquidCli","/Cli","org.ukui.LiquidCli",action.isEmpty()?"ImportDropAt":"ImportDropActionAt");
        if(action.isEmpty())call.setArguments({manifest,anchor.x(),anchor.y(),anchor.width(),anchor.height()});
        else call.setArguments({manifest,action,anchor.x(),anchor.y(),anchor.width(),anchor.height()});
        auto *watcher=new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call,1500),this);
        connect(watcher,&QDBusPendingCallWatcher::finished,this,[this,manifest,anchor,attempt,action](QDBusPendingCallWatcher *w){
            const QDBusPendingReply<bool> reply=*w;w->deleteLater();if(!reply.isError()){if(!reply.value())setToolTip("AI小站未能接收内容，请重新拖入");return;}
            const auto name=reply.error().name();
            if(name=="org.freedesktop.DBus.Error.ServiceUnknown"||name=="org.freedesktop.DBus.Error.NameHasNoOwner") {
                const QString a=QString("%1,%2,%3,%4").arg(anchor.x()).arg(anchor.y()).arg(anchor.width()).arg(anchor.height());
                QStringList arguments{"--drop",manifest,"--anchor",a};if(!action.isEmpty())arguments<<"--drop-action"<<action;
                if(!QProcess::startDetached(launcher(),arguments))setToolTip("无法启动 AI小站接收拖放");
            } else if(!action.isEmpty()&&name=="org.freedesktop.DBus.Error.UnknownMethod")sendDrop(manifest,anchor,attempt); // older AI小站: just insert
            else if(attempt<12&&(name=="org.freedesktop.DBus.Error.UnknownObject"||name=="org.freedesktop.DBus.Error.NoReply"))QTimer::singleShot(150,this,[this,manifest,anchor,attempt,action]{sendDrop(manifest,anchor,attempt+1,action);});
            else setToolTip("AI小站未能接收内容，请重新拖入");
        });
    }
    void launch(Launch action) {
        if(launching)return;
        const QRect anchor(mapToGlobal(QPoint()),this->size());
        const auto method=action==Launch::Settings?"PreferencesAt":action==Launch::Open?"ShowAt":"ToggleAt";
        auto call=QDBusMessage::createMethodCall("org.ukui.LiquidCli","/Cli","org.ukui.LiquidCli",method);
        call.setArguments({anchor.x(),anchor.y(),anchor.width(),anchor.height()});
        launching=true;auto *watcher=new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call,1200),this);
        connect(watcher,&QDBusPendingCallWatcher::finished,this,[this,action,anchor](QDBusPendingCallWatcher *w){
            const QDBusPendingReply<> reply=*w;w->deleteLater();
            if(reply.isError()) {
                const auto name=reply.error().name();
                if(name=="org.freedesktop.DBus.Error.ServiceUnknown"||name=="org.freedesktop.DBus.Error.NameHasNoOwner") {
                    const QString path=launcher();
                    if(QFileInfo(path).isExecutable()) {
                        const QString a=QString("%1,%2,%3,%4").arg(anchor.x()).arg(anchor.y()).arg(anchor.width()).arg(anchor.height());
                        const QString flag=action==Launch::Settings?"--settings":action==Launch::Open?"--show":"--toggle";
                        QProcess::startDetached(path,{flag,"--anchor",a});
                    }else setToolTip("尚未安装 AI小站");
                }
                // NoReply must not spawn another instance: the live UI may be busy.
            }
            QTimer::singleShot(250,this,[this]{launching=false;});
        });
    }
};
QFont metricFont(int pixels,bool bold=false) {
    QFont font("DejaVu Sans Mono");font.setPixelSize(pixels);font.setBold(bold);return font;
}
class MinimalClock final : public QObject {
public:
    MinimalClock(QWidget *date,QObject *parent):QObject(parent),calendar(date) {
        button=date->findChild<QAbstractButton*>();if(!button)button=date;
        calendarMin=date->minimumSize();calendarMax=date->maximumSize();buttonMin=button->minimumSize();buttonMax=button->maximumSize();
        const QFontMetrics small(metricFont(10)),large(metricFont(12,true));
        const int width=qMax(small.horizontalAdvance("12/30 周四"),large.horizontalAdvance("23:59"))+4;
        button->setFixedSize(width,36);date->setFixedSize(width,36);button->setProperty("stationMinimalClock",true);button->installEventFilter(this);button->setToolTip("日历 · 待办 · 农历与节假日");refresh();
    }
    void restore() {
        if(button){button->removeEventFilter(this);button->setProperty("stationMinimalClock",false);button->setMinimumSize(buttonMin);button->setMaximumSize(buttonMax);}
        if(calendar){calendar->setMinimumSize(calendarMin);calendar->setMaximumSize(calendarMax);}
    }
    void refresh() {
        const auto now=QDateTime::currentDateTime();const QStringList weeks{"周一","周二","周三","周四","周五","周六","周日"};
        const QString nextTime=now.toString("HH:mm"),nextDate=now.toString("MM/dd ")+weeks[now.date().dayOfWeek()-1];
        if(time!=nextTime||dateText!=nextDate){time=nextTime;dateText=nextDate;if(button)button->update();}
    }
protected:
    bool eventFilter(QObject *,QEvent *event) override {
        if(!button)return false;
        // Consume the complete activation sequence before the OEM button's
        // handlers. The native calendar must never be opened as a fallback.
        if(event->type()==QEvent::MouseButtonPress||event->type()==QEvent::MouseButtonRelease||event->type()==QEvent::MouseButtonDblClick){
            auto *mouse=static_cast<QMouseEvent*>(event);
            if(mouse->button()==Qt::LeftButton){
                if(event->type()==QEvent::MouseButtonRelease && button->rect().contains(mouse->pos()))openCalendar();
                event->accept();return true;
            }
        }
        if(event->type()==QEvent::KeyPress||event->type()==QEvent::KeyRelease){
            auto *key=static_cast<QKeyEvent*>(event);
            if(key->key()==Qt::Key_Space||key->key()==Qt::Key_Return||key->key()==Qt::Key_Enter){
                if(event->type()==QEvent::KeyRelease&&!key->isAutoRepeat())openCalendar();
                event->accept();return true;
            }
        }
        if(event->type()!=QEvent::Paint||!button)return false;
        QPainter p(button);p.setRenderHint(QPainter::TextAntialiasing);const int top=(button->height()-28)/2;
        const bool light=LquiEffects::lightGlass();
        p.setFont(metricFont(12,true));p.setPen(QColor(light?QStringLiteral("#142230"):QStringLiteral("#e2e8f0")));p.drawText(QRect(0,top,button->width(),15),Qt::AlignRight|Qt::AlignVCenter,time);
        p.setFont(metricFont(10));p.setPen(QColor(light?QStringLiteral("#3c5064"):QStringLiteral("#94a3b8")));p.drawText(QRect(0,top+15,button->width(),13),Qt::AlignRight|Qt::AlignVCenter,dateText);
        return true;
    }
private:
    void openCalendar(){
        if(lastCalendarOpen.isValid()&&lastCalendarOpen.elapsed()<250)return;
        lastCalendarOpen.start();
        if(!LquiCalendar::open(QRect(button->mapToGlobal(QPoint()),button->size())))
            button->setToolTip("独立日历尚未安装或无法启动，请重新安装 LQ UI 日历组件。");
    }
    QElapsedTimer lastCalendarOpen;
    QPointer<QWidget> calendar,button;QSize calendarMin,calendarMax,buttonMin,buttonMax;QString time,dateText;
};
namespace {
bool claudeQuotaEnabled() {
    return qApp->property("liquidDockClaudeQuota").toBool();
}
QColor quotaRemainingColor(int rem, bool light) {
    if (rem < 0) return QColor(light ? QStringLiteral("#475569") : QStringLiteral("#64748b"));
    if (rem > 60) return QColor(light ? QStringLiteral("#0284c7") : QStringLiteral("#38bdf8"));
    if (rem > 30) return QColor(light ? QStringLiteral("#d97706") : QStringLiteral("#fbbf24"));
    return QColor(light ? QStringLiteral("#dc2626") : QStringLiteral("#f87171"));
}
bool containsControlChar(const QString &value) {
    for (const QChar ch : value) {
        if (ch == QLatin1Char('\0') || ch == QLatin1Char('\r') || ch == QLatin1Char('\n'))
            return true;
    }
    return false;
}
bool isLoopbackHost(const QString &host) {
    const QString lower = host.trimmed().toLower();
    return lower == QStringLiteral("localhost")
        || lower == QStringLiteral("127.0.0.1")
        || lower == QStringLiteral("::1");
}
QByteArray readLocalQuotaFile(const QString &path, qint64 maxBytes) {
    const QByteArray encoded = QFile::encodeName(path);
    const int fd = ::open(encoded.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return {};
    struct stat st{};
    if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 || st.st_size > maxBytes) {
        ::close(fd);
        return {};
    }
    QByteArray out;
    out.reserve(int(qMin<qint64>(st.st_size, maxBytes)));
    char buf[8192];
    while (out.size() <= maxBytes) {
        const ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n > 0) {
            if (out.size() + n > maxBytes) {
                ::close(fd);
                return {};
            }
            out.append(buf, int(n));
        } else if (n == 0) {
            break;
        } else if (errno == EINTR) {
            continue;
        } else {
            ::close(fd);
            return {};
        }
    }
    ::close(fd);
    return out;
}
QString escapeCurlConfig(const QString &value) {
    QString out = value;
    out.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    out.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    return out;
}
void setDockMetricVisible(const char *property, const QString &key, bool show) {
    QSettings settings(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
                       + QStringLiteral("/ukui/liquid-panel.ini"), QSettings::IniFormat);
    settings.setValue(key, show);
    settings.sync();
    qApp->setProperty(property, show);
}
}
class Readout final : public QWidget {
public:
    std::function<void()> onRefreshQuota;
    explicit Readout(QWidget *parent):QWidget(parent) {
        setAccessibleName(QStringLiteral("温度、网速与 Claude 用量监控"));
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::ArrowCursor);
        setObjectName("aiStationReadout");setMinimumHeight(36);setFont(metricFont(11));
        const QFontMetrics number(metricFont(11,true)),small(metricFont(10)),normal(metricFont(11));
        labelWidth=normal.horizontalAdvance("TEMP");valueWidth=number.horizontalAdvance("150°C");
        thermalWidth=qMax(labelWidth+4+valueWidth,small.horizontalAdvance("PEAK 150°C"));
        numberWidth=normal.horizontalAdvance("9999");unitWidth=normal.horizontalAdvance("MB/s");
        quotaWidth=kRingSize*2+kRingGap;
        setChannels(true,true,false);
        setProperty("stationStyle","minimal");setMouseTracking(true);
    }
    void setChannels(bool temperature,bool bandwidth,bool claudeQuota=false){
        showHeat=temperature;showNet=bandwidth;showQuota=claudeQuota;
        int x=0;
        if(showHeat)x+=thermalWidth+17;
        networkX=x;
        if(showNet)x+=11+numberWidth+3+unitWidth+16;
        quotaX=x;
        if(showQuota)x+=quotaWidth+12;
        setFixedWidth(x);
        setVisible(showHeat||showNet||showQuota);
        refreshToolTip();
        update();
    }
    void setValues(const StationMetrics::Thermal &t,const StationMetrics::Rates &r) {
        const QStringList next{t.current>=0?QString::number(qRound(t.current))+"°C":"—",
            "PEAK "+(t.peak>=0?QString::number(qRound(t.peak))+"°C":"—"),
            r.valid?StationMetrics::rate(r.down):"—",r.valid?StationMetrics::rate(r.up):"—"};
        if(next!=lines){lines=next;update();}
    }
    void setQuota(const ClaudeQuota &q) {
        if (q == quota) return;
        quota = q;
        rem5h = q.rem5h >= 0 ? qBound(0, q.rem5h, 100) : (q.used5h >= 0 ? qBound(0, 100 - q.used5h, 100) : -1);
        rem7d = q.rem7d >= 0 ? qBound(0, q.rem7d, 100) : (q.used7d >= 0 ? qBound(0, 100 - q.used7d, 100) : -1);
        quotaText5h = (q.valid && rem5h >= 0) ? QString::number(rem5h) : QStringLiteral("—");
        quotaText7d = (q.valid && rem7d >= 0) ? QString::number(rem7d) : QStringLiteral("—");
        if (q.valid && (rem5h >= 0 || rem7d >= 0)) {
            QStringList parts;
            if (rem5h >= 0) {
                QString p5 = QStringLiteral("5h 剩 %1%").arg(rem5h);
                if (!q.reset5h.isEmpty()) p5 += QStringLiteral(" (%1)").arg(q.reset5h);
                parts << p5;
            }
            if (rem7d >= 0) {
                QString p7 = QStringLiteral("7d 剩 %1%").arg(rem7d);
                if (!q.reset7d.isEmpty()) p7 += QStringLiteral(" (%1)").arg(q.reset7d);
                parts << p7;
            }
            quotaDetail = parts.join(QStringLiteral(" · "));
        } else {
            quotaDetail = QStringLiteral("Claude 用量：暂无数据");
        }
        setAccessibleDescription(quotaDetail);
        refreshToolTip();
        update();
    }
protected:
    void contextMenuEvent(QContextMenuEvent *e) override {
        auto *m = new QMenu(this);
        m->setAttribute(Qt::WA_DeleteOnClose);
        if (showQuota && !quotaDetail.isEmpty()) {
            auto *info = m->addAction(quotaDetail);
            info->setEnabled(false);
            m->addSeparator();
        }
        auto *temp = m->addAction(QStringLiteral("显示温度与近 5 分钟峰值"));
        temp->setObjectName(QStringLiteral("liquidDockTemperatureAction"));
        temp->setCheckable(true);
        temp->setChecked(showHeat);
        connect(temp, &QAction::triggered, this, [](bool on) {
            setDockMetricVisible("liquidDockTemperature", QStringLiteral("controls/showTemperature"), on);
        });
        auto *net = m->addAction(QStringLiteral("显示实时上下行网速"));
        net->setObjectName(QStringLiteral("liquidDockBandwidthAction"));
        net->setCheckable(true);
        net->setChecked(showNet);
        connect(net, &QAction::triggered, this, [](bool on) {
            setDockMetricVisible("liquidDockBandwidth", QStringLiteral("controls/showBandwidth"), on);
        });
        auto *qAct = m->addAction(QStringLiteral("显示 Claude 用量 (5H / 7D)"));
        qAct->setObjectName(QStringLiteral("liquidDockClaudeQuotaAction"));
        qAct->setCheckable(true);
        qAct->setChecked(showQuota);
        connect(qAct, &QAction::triggered, this, [](bool on) {
            setDockMetricVisible("liquidDockClaudeQuota", QStringLiteral("controls/showClaudeQuota"), on);
        });
        if (showQuota && onRefreshQuota) {
            auto *refreshQ = m->addAction(QStringLiteral("立即刷新 Claude 用量"));
            refreshQ->setObjectName(QStringLiteral("liquidDockRefreshClaudeQuotaAction"));
            connect(refreshQ, &QAction::triggered, this, [this] {
                if (onRefreshQuota) onRefreshQuota();
            });
        }
        m->addSeparator();
        auto *hideAll = m->addAction(QStringLiteral("隐藏全部监控项"));
        hideAll->setObjectName(QStringLiteral("liquidDockHideMetricsAction"));
        connect(hideAll, &QAction::triggered, this, [] {
            setDockMetricVisible("liquidDockTemperature", QStringLiteral("controls/showTemperature"), false);
            setDockMetricVisible("liquidDockBandwidth", QStringLiteral("controls/showBandwidth"), false);
            setDockMetricVisible("liquidDockClaudeQuota", QStringLiteral("controls/showClaudeQuota"), false);
        });
        auto *settings = m->addAction(QStringLiteral("任务栏布局设置…"));
        settings->setObjectName(QStringLiteral("liquidDockLayoutSettingsAction"));
        connect(settings, &QAction::triggered, this, [] {
            LquiSettings::open(QStringLiteral("panel:layout"));
        });
        m->popup(e->globalPos());
        e->accept();
    }
    void paintEvent(QPaintEvent *) override {
        const bool hasSys = (lines.size() == 4);
        if (!hasSys && !showQuota) return;
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const int top=(height()-28)/2;
        const bool light=LquiEffects::lightGlass();
        const QColor divider(light?QColor(20,38,58,42):QColor("#334155"));
        if(showHeat && hasSys){
            p.setFont(metricFont(11));p.setPen(QColor(light?QStringLiteral("#3c5064"):QStringLiteral("#94a3b8")));p.drawText(QRect(0,top,labelWidth,15),Qt::AlignLeft|Qt::AlignVCenter,"TEMP");
            p.setFont(metricFont(11,true));p.setPen(QColor(light?QStringLiteral("#b45309"):QStringLiteral("#fcd34d")));p.drawText(QRect(labelWidth+4,top,valueWidth,15),Qt::AlignRight|Qt::AlignVCenter,lines[0]);
            p.setFont(metricFont(10));p.setPen(QColor(light?QStringLiteral("#475569"):QStringLiteral("#64748b")));p.drawText(QRect(0,top+15,thermalWidth,13),Qt::AlignLeft|Qt::AlignVCenter,lines[1]);
            if(showNet||showQuota){p.setPen(divider);p.drawLine(thermalWidth+8,(height()-20)/2,thermalWidth+8,(height()+20)/2);}
        }
        if(showNet && hasSys){
            for(int i=0;i<2;++i) {
                const QColor ink(i==0?(light?QStringLiteral("#0e7490"):QStringLiteral("#22d3ee")):(light?QStringLiteral("#3c5064"):QStringLiteral("#94a3b8")));const qreal cy=top+(i==0?7.5:21.5),cx=networkX+3,dir=i==0?1:-1;
                p.setPen(QPen(ink,1.15,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
                p.drawLine(QPointF(cx,cy-dir*3),QPointF(cx,cy+dir*3));
                p.drawLine(QPointF(cx-2.2,cy+dir*.8),QPointF(cx,cy+dir*3));p.drawLine(QPointF(cx+2.2,cy+dir*.8),QPointF(cx,cy+dir*3));
                const auto cells=lines[i+2].split(' ');p.setFont(metricFont(11));p.setPen(ink);
                const QRect row(networkX+11,top+(i==0?0:15),numberWidth, i==0?15:13);
                p.drawText(row,Qt::AlignRight|Qt::AlignVCenter,cells.value(0));
                p.drawText(QRect(row.right()+4,row.top(),unitWidth,row.height()),Qt::AlignLeft|Qt::AlignVCenter,cells.value(1));
            }
            if(showQuota){const int dx=networkX+11+numberWidth+3+unitWidth+8;p.setPen(divider);p.drawLine(dx,(height()-20)/2,dx,(height()+20)/2);}
        }
        if(showQuota){
            auto drawRing = [&](int rx, int rem, const QString &text, const QString &tag) {
                const int ry = (height() - kRingSize) / 2;
                const QRectF arcRect(rx + 1.5, ry + 1.5, kRingSize - 3.0, kRingSize - 3.0);
                const QColor track(light ? QColor(20, 38, 58, 36) : QColor(148, 163, 184, 54));
                const QColor color = quotaRemainingColor(quota.valid ? rem : -1, light);
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(track, 2.1, Qt::SolidLine, Qt::RoundCap));
                p.drawEllipse(arcRect);
                if (quota.valid && rem > 0) {
                    const int span = -qRound(16.0 * 360.0 * qBound(0, rem, 100) / 100.0);
                    p.setPen(QPen(color, 2.2, Qt::SolidLine, Qt::RoundCap));
                    p.drawArc(arcRect, 90 * 16, span);
                }
                p.setFont(metricFont(text.size() >= 3 ? 8 : 9, true));
                p.setPen(color);
                p.drawText(QRectF(rx, ry + 3.0, kRingSize, 13.0), Qt::AlignHCenter | Qt::AlignVCenter, text);
                p.setFont(metricFont(7));
                p.setPen(QColor(light ? QStringLiteral("#475569") : QStringLiteral("#94a3b8")));
                p.drawText(QRectF(rx, ry + 14.5, kRingSize, 10.0), Qt::AlignHCenter | Qt::AlignVCenter, tag);
            };
            drawRing(quotaX, rem5h, quotaText5h, QStringLiteral("5h"));
            drawRing(quotaX + kRingSize + kRingGap, rem7d, quotaText7d, QStringLiteral("7d"));
        }
        if(width()>8){p.setPen(divider);p.drawLine(width()-8,(height()-20)/2,width()-8,(height()+20)/2);}
    }
private:
    static constexpr int kRingSize = 28;
    static constexpr int kRingGap = 5;
    void refreshToolTip() {
        QStringList parts;
        if (showHeat && showNet) parts << QStringLiteral("温度、峰值与上下行网速");
        else if (showHeat) parts << QStringLiteral("当前温度与近 5 分钟峰值");
        else if (showNet) parts << QStringLiteral("实时上下行网速");
        if (showQuota) parts << QStringLiteral("Claude Pro 用量");
        setToolTip(parts.join(QStringLiteral(" · ")));
    }
    bool showHeat=true,showNet=true,showQuota=false;
    QStringList lines;
    ClaudeQuota quota;
    int rem5h=-1,rem7d=-1;
    QString quotaText5h=QStringLiteral("—"),quotaText7d=QStringLiteral("—");
    QString quotaDetail=QStringLiteral("Claude 用量：暂无数据");
    int labelWidth=0,valueWidth=0,thermalWidth=0,numberWidth=0,unitWidth=0,networkX=0;
    int quotaWidth=0,quotaX=0;
};
class Cluster final : public QWidget {
public:
    explicit Cluster(QWidget *date,QWidget *parent):QWidget(parent),calendar(date) {
        setObjectName("aiStationCluster");setProperty("stationStyle","minimal");setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Expanding);setMouseTracking(true);
        auto *layout=new QHBoxLayout(this);layout->setContentsMargins(10,0,2,0);layout->setSpacing(0);
        readout=new Readout(this);readout->onRefreshQuota=[this]{fetchClaudeQuota();};layout->addWidget(readout);face=new MinimalClock(date,this);
        layout->addWidget(date,0,Qt::AlignVCenter);date->show();layout->addSpacing(18);
        orb=new Orb(this);layout->addWidget(orb,0,Qt::AlignVCenter);
        readout->installEventFilter(this);date->installEventFilter(this);
        minute.setSingleShot(true);minute.setTimerType(Qt::PreciseTimer);
        connect(&minute,&QTimer::timeout,this,[this]{refreshClock();});
        quotaTimer.setInterval(60000);
        connect(&quotaTimer,&QTimer::timeout,this,[this]{fetchClaudeQuota();});
        connect(&ResourceHub::instance()->frames,&ResourceFrames::available,this,[this](const QJsonObject &v){
            if(!isVisible()||readout->isHidden())return;
            StationMetrics::Thermal heat;heat.current=v["temperature"].toDouble(-1);heat.peak=v["peak"].toDouble(-1);
            heat.label=v["thermalLabel"].toString();
            StationMetrics::Rates net;net.down=v["down"].toDouble(-1);net.up=v["up"].toDouble(-1);net.valid=net.down>=0&&net.up>=0;
            readout->setValues(heat,net);++samples;
        });
        syncChannels();
    }
    ~Cluster() override {
        if (auto *proc = quotaProc.data()) {
            quotaProc = nullptr;
            proc->disconnect(this);
            if (proc->state() != QProcess::NotRunning) {
                proc->setParent(QCoreApplication::instance());
                connect(proc, &QProcess::stateChanged, proc, [proc](QProcess::ProcessState state) {
                    if (state == QProcess::NotRunning) proc->deleteLater();
                });
                proc->kill();
            } else {
                proc->deleteLater();
            }
        }
    }
    void clearQuota(){quotaTime={};readout->setQuota(ClaudeQuota{});}
    // One missed refresh keeps the last reading; a long outage must not.
    void quotaFailed(){
        const qint64 age=quotaTime.isValid()?quotaTime.secsTo(QDateTime::currentDateTime()):-1;
        if(age<0||age>=15*60)clearQuota();
    }
    void fetchClaudeQuota(){
        if(!isVisible()||!claudeQuotaEnabled()||quotaProc)return;
        constexpr qint64 kMaxQuotaBytes = 262144;
        const QString envPath=QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
            +QStringLiteral("/ukui/claude-quota.env");
        QFile f(envPath);
        if(!f.open(QIODevice::ReadOnly|QIODevice::Text)){clearQuota();return;}
        QString url,key;
        while(!f.atEnd()){
            const QString line=QString::fromUtf8(f.readLine()).trimmed();
            if(line.isEmpty()||line.startsWith(QLatin1Char('#')))continue;
            const int eq=line.indexOf(QLatin1Char('='));
            if(eq<=0)continue;
            const QString k=line.left(eq).trimmed();
            QString v=line.mid(eq+1).trimmed();
            if(v.size()>=2&&((v.front()==QLatin1Char('"')&&v.back()==QLatin1Char('"'))||(v.front()==QLatin1Char('\'')&&v.back()==QLatin1Char('\''))))
                v=v.mid(1,v.size()-2);
            if(k==QStringLiteral("MAGPIE_QUOTA_URL"))url=v;
            else if(k==QStringLiteral("MAGPIE_QUOTA_KEY"))key=v;
        }
        if(url.isEmpty()||containsControlChar(url)||containsControlChar(key)){clearQuota();return;}
        const QUrl parsed(url);
        if(parsed.isLocalFile()){
            const QByteArray payload=readLocalQuotaFile(parsed.toLocalFile(),kMaxQuotaBytes);
            const auto q=!payload.isEmpty()?ClaudeQuota::parse(payload):ClaudeQuota{};
            if(q.valid){quotaTime=QDateTime::currentDateTime();readout->setQuota(q);}
            else quotaFailed();
            return;
        }
        const QString scheme=parsed.scheme().toLower();
        const bool allowedHttps=(scheme==QStringLiteral("https"));
        const bool allowedLoopbackHttp=(scheme==QStringLiteral("http")&&isLoopbackHost(parsed.host()));
        if(!parsed.isValid()||parsed.host().isEmpty()||(!allowedHttps&&!allowedLoopbackHttp)){
            quotaFailed();
            return;
        }
        auto *proc=new QProcess(this);
        quotaProc=proc;
        auto buffer=std::make_shared<QByteArray>();
        auto overflow=std::make_shared<bool>(false);
        auto finishedHandled=std::make_shared<bool>(false);
        auto *timeout=new QTimer(proc);
        timeout->setSingleShot(true);
        timeout->start(6000);
        const QByteArray cfgBytes=([&]{
            QString cfg=QStringLiteral("url = \"%1\"\n").arg(escapeCurlConfig(url));
            if(!key.isEmpty())
                cfg+=QStringLiteral("header = \"Authorization: Bearer %1\"\n").arg(escapeCurlConfig(key));
            return cfg.toUtf8();
        })();
        connect(timeout,&QTimer::timeout,proc,[proc]{
            if(proc->state()!=QProcess::NotRunning)proc->kill();
        });
        connect(proc,&QProcess::started,this,[proc,cfgBytes]{
            proc->write(cfgBytes);
            proc->closeWriteChannel();
        });
        connect(proc,&QProcess::readyReadStandardOutput,this,[proc,buffer,overflow,kMaxQuotaBytes]{
            const QByteArray chunk=proc->readAllStandardOutput();
            if(buffer->size()+chunk.size()>kMaxQuotaBytes){
                *overflow=true;
                proc->kill();
                return;
            }
            buffer->append(chunk);
        });
        connect(proc,&QProcess::errorOccurred,this,[this,proc,finishedHandled](QProcess::ProcessError err){
            if(err!=QProcess::FailedToStart||*finishedHandled)return;
            *finishedHandled=true;
            quotaFailed();
            if(quotaProc==proc)quotaProc=nullptr;
            proc->deleteLater();
        });
        connect(proc,QOverload<int,QProcess::ExitStatus>::of(&QProcess::finished),this,
                [this,proc,buffer,overflow,finishedHandled,kMaxQuotaBytes](int exitCode,QProcess::ExitStatus exitStatus){
            if(*finishedHandled)return;
            *finishedHandled=true;
            const QByteArray tail=proc->readAllStandardOutput();
            if(buffer->size()+tail.size()>kMaxQuotaBytes)*overflow=true;
            else buffer->append(tail);
            const auto q=!*overflow && exitStatus==QProcess::NormalExit && exitCode==0
                ? ClaudeQuota::parse(*buffer) : ClaudeQuota{};
            if(q.valid){quotaTime=QDateTime::currentDateTime();readout->setQuota(q);}
            else quotaFailed();
            if(quotaProc==proc)quotaProc=nullptr;
            proc->deleteLater();
        });
        const QString proto=allowedHttps?QStringLiteral("=https"):QStringLiteral("=http");
        proc->start(QStringLiteral("/usr/bin/curl"),{
            QStringLiteral("--disable"),
            QStringLiteral("-fsS"),
            QStringLiteral("--proto"),proto,
            QStringLiteral("--proto-redir"),QStringLiteral("=https"),
            QStringLiteral("--max-redirs"),QStringLiteral("3"),
            QStringLiteral("--max-time"),QStringLiteral("4"),
            QStringLiteral("--max-filesize"),QString::number(kMaxQuotaBytes),
            QStringLiteral("-K"),QStringLiteral("-")
        });
    }
    void syncChannels(){
        auto enabled=[](const char *key){const auto v=qApp->property(key);return !v.isValid()||v.toBool();};
        const bool heat=enabled("liquidDockTemperature"),net=enabled("liquidDockBandwidth"),quota=claudeQuotaEnabled();
        readout->setChannels(heat,net,quota);
        ResourceHub::instance()->demand(this,isVisible()?((heat?ResourceHub::Thermal:0)|(net?ResourceHub::Network:0)):0);
        if(isVisible()&&quota){
            if(!quotaTimer.isActive())quotaTimer.start(60000);
            fetchClaudeQuota();
        }else{
            quotaTimer.stop();
        }
        if (auto *l = layout()) l->activate();
        updateGeometry();
        if (auto *p = parentWidget()) {
            if (auto *pl = p->layout()) pl->activate();
            p->updateGeometry();
        }
        if (auto *win = window()) {
            if (auto *wl = win->layout()) wl->activate();
            win->update();
        }
    }
    void refreshClock(){
        face->refresh();
        if(isVisible())minute.start(int(60000-QDateTime::currentMSecsSinceEpoch()%60000));
    }
    void restoreCalendar() {
        face->restore();if(!calendar||!parentWidget()||!parentWidget()->layout())return;
        layout()->removeWidget(calendar);calendar->setParent(parentWidget());parentWidget()->layout()->addWidget(calendar);calendar->show();calendar=nullptr;
    }
    void reserveDesktopCorner(const QRect &corner) {
        const QRect overlap = window()->geometry().intersected(corner);
        const int right = overlap.isEmpty() ? 2 : overlap.width() + 4;
        if (layout()->contentsMargins().right() != right)
            layout()->setContentsMargins(10, 0, right, 0);
    }
    int samples=0;
protected:
    void showEvent(QShowEvent *) override {
        orb->refreshPet();
        refreshClock();syncChannels();
    }
    void hideEvent(QHideEvent *) override {minute.stop();quotaTimer.stop();ResourceHub::instance()->demand(this,0);}
    void enterEvent(QEvent *event) override {update();QWidget::enterEvent(event);}
    void leaveEvent(QEvent *event) override {update();QWidget::leaveEvent(event);}
    bool eventFilter(QObject *,QEvent *event) override {if(event->type()==QEvent::Enter||event->type()==QEvent::Leave||event->type()==QEvent::MouseMove)update();return false;}
    void paintEvent(QPaintEvent *) override {
        if(property("liquidUnifiedStatus").toBool())return;
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);const QRectF r(.5,(height()-36)/2.,qMax(1,orb->x()-8),36);
        const bool hover=r.contains(mapFromGlobal(QCursor::pos()));
        const bool light=LquiEffects::lightGlass();
        if(light){p.setBrush(QColor(255,255,255,165));p.setPen(QPen(QColor(20,38,58,38),1));}
        else{p.setBrush(QColor(0,0,0,102));p.setPen(QPen(hover?QColor("#475569"):QColor(51,65,85,180),1));}
        p.drawRoundedRect(r,10,10);
    }
private:
    QPointer<QWidget> calendar;Orb *orb=nullptr;MinimalClock *face=nullptr;
    Readout *readout;QTimer minute;QTimer quotaTimer;QPointer<QProcess> quotaProc;QDateTime quotaTime;
};
class DesktopCorner final : public QAbstractButton {
public:
    explicit DesktopCorner(QWidget *wrapper):QAbstractButton(wrapper?wrapper->window():nullptr),owner(wrapper) {
        setWindowFlags(Qt::Tool|Qt::FramelessWindowHint|Qt::WindowStaysOnTopHint|Qt::WindowDoesNotAcceptFocus|Qt::X11BypassWindowManagerHint);
        setObjectName("aiStationDesktopCorner");setWindowTitle("显示桌面");
        setAttribute(Qt::WA_TranslucentBackground);setAttribute(Qt::WA_ShowWithoutActivating);setAttribute(Qt::WA_X11NetWmWindowTypeDock);
        setFocusPolicy(Qt::NoFocus);setToolTip("显示桌面 · 再次点击恢复窗口");setAccessibleName("显示桌面");
        setAccessibleDescription("单击显示桌面，再次单击恢复窗口。");setCursor(Qt::PointingHandCursor);
        connect(this,&QAbstractButton::clicked,this,[]{
            // EWMH is also what the desktop's native window-manager backend
            // uses. No shell process, desktop polling, or activation needed.
            Display *display=XOpenDisplay(nullptr);if(!display)return;
            const Window root=DefaultRootWindow(display);const Atom property=XInternAtom(display,"_NET_SHOWING_DESKTOP",False);
            Atom type;int format=0;unsigned long count=0,remaining=0;unsigned char *data=nullptr;bool showing=false;
            if(XGetWindowProperty(display,root,property,0,1,False,XA_CARDINAL,&type,&format,&count,&remaining,&data)==Success&&data&&format==32&&count)showing=*reinterpret_cast<unsigned long*>(data)!=0;
            if(data)XFree(data);
            XEvent event{};event.xclient.type=ClientMessage;event.xclient.window=root;event.xclient.message_type=property;event.xclient.format=32;event.xclient.data.l[0]=showing?0:1;
            XSendEvent(display,root,False,SubstructureNotifyMask|SubstructureRedirectMask,&event);XFlush(display);XCloseDisplay(display);
        });
        place();
        // KWin may round a dock's initial map rectangle on fractional scaling.
        // Reassert once after mapping so the hot corner reaches both edges.
        QTimer::singleShot(120,this,[this]{place();});
    }
    QWidget *wrapper() const{return owner;}
    void place() {
        if(!owner){hide();return;}
        auto *panel=owner->window();auto *screen=QGuiApplication::screenAt(panel->geometry().center());if(!screen)screen=QGuiApplication::primaryScreen();if(!screen)return;
        const auto area=screen->geometry();const int h=qBound(28,panel->height(),64);
        constexpr int edgeWidth = 8;
        const QRect target(area.right()-edgeWidth+1,area.bottom()-h+1,edgeWidth,h);
        setGeometry(target);owner->hide();show();setGeometry(target);raise();snapOuterEdges();
    }
    void restore() {
        hide();if(owner)owner->show();
    }
protected:
    void enterEvent(QEvent *event) override{update();QAbstractButton::enterEvent(event);}
    void leaveEvent(QEvent *event) override{update();QAbstractButton::leaveEvent(event);}
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const bool pressed = isDown();
        const bool hovered = underMouse();
        const qreal length = qMin(height() - 8, pressed ? 20 : hovered ? 28 : 16);
        const qreal stroke = (hovered || pressed) ? 2.5 : 2.0;
        const QRectF grip((width() - stroke) / 2, (height() - length) / 2, stroke, length);

        // A dark rim keeps the light handle legible against wallpaper as well as the Dock.
        const bool light=LquiEffects::lightGlass();
        painter.setPen(Qt::NoPen);
        painter.setBrush(light?QColor(20,38,58,hovered||pressed?90:55):QColor(17,24,34,hovered||pressed?110:75));
        painter.drawRoundedRect(grip.adjusted(-1, -1, 1, 1), stroke / 2 + 1, stroke / 2 + 1);
        painter.setBrush(pressed?(light?QColor("#1d74d8"):QColor(138,207,255))
            :(light?QColor(20,38,58,hovered?235:155):QColor(224,238,250,hovered?245:145)));
        painter.drawRoundedRect(grip, stroke / 2, stroke / 2);
    }
private:
    void snapOuterEdges() {
        // Qt 5 fractional scaling can round the client's far edge inward by
        // one physical pixel. Correct only tiny gaps at the X root boundary.
        Display *display=XOpenDisplay(nullptr);if(!display)return;
        const Window root=DefaultRootWindow(display),window=Window(winId());
        XWindowAttributes bounds{},client{};int x=0,y=0;Window child;
        if(XGetWindowAttributes(display,root,&bounds)&&XGetWindowAttributes(display,window,&client)&&XTranslateCoordinates(display,window,root,0,0,&x,&y,&child)) {
            const int dx=bounds.width-x-client.width,dy=bounds.height-y-client.height;
            const int nx=x+(dx>0&&dx<=3?dx:0),ny=y+(dy>0&&dy<=3?dy:0);
            if(nx!=x||ny!=y) {
                // The tiny corner surface is unmanaged, like a tooltip, so
                // this physical move cannot be rounded back by the WM.
                XMoveWindow(display,window,nx,ny);XFlush(display);
            }
        }
        XCloseDisplay(display);
    }
    QPointer<QWidget> owner;
};
bool hideOemAssistantEnabled() {
    const auto v = qApp ? qApp->property("liquidHideOemAssistant") : QVariant();
    return !v.isValid() || v.toBool();
}
bool isOemAiAssistant(const QWidget *w) {
    if (!w || !w->window() || !w->window()->inherits("UKUIPanel"))
        return false;
    const QString name = w->objectName();
    if (name.startsWith(QLatin1String("aiStation")) || name.startsWith(QLatin1String("liquid")))
        return false;
    const QString cls = QString::fromLatin1(w->metaObject()->className());
    return name.contains(QLatin1String("aiassistant"), Qt::CaseInsensitive)
        || cls.contains(QLatin1String("AIAssistant"), Qt::CaseInsensitive);
}
}
PanelAiStation::PanelAiStation(QObject *parent):QObject(parent) {
    qApp->setProperty("lquiCalendarGeometryEnabled",true);
    if(auto detach=reinterpret_cast<void (*)()>(dlsym(RTLD_DEFAULT,"lqui_calendar_detach_preload")))detach();
    pending.setSingleShot(true);connect(&pending,&QTimer::timeout,this,&PanelAiStation::attach);
    qApp->installEventFilter(this);schedule();
    // Floating widgets must go away while QApplication's widget/platform
    // state still exists, before its QObject children are finally deleted.
    connect(qApp,&QCoreApplication::aboutToQuit,this,&PanelAiStation::shutdown);
    const auto watchScreen=[this](QScreen *screen){connect(screen,&QScreen::geometryChanged,this,[this]{schedule();});};
    for(auto *screen:QGuiApplication::screens())watchScreen(screen);
    connect(qApp,&QGuiApplication::screenAdded,this,[this,watchScreen](QScreen *screen){watchScreen(screen);schedule();});
    connect(qApp,&QGuiApplication::screenRemoved,this,[this]{schedule();});
}
PanelAiStation::~PanelAiStation() {
    shutdown();
}
void PanelAiStation::shutdown() {
    if(stopping)return;stopping=true;pending.stop();
    if(qApp){qApp->setProperty("lquiCalendarGeometryEnabled",false);qApp->removeEventFilter(this);}
    if(serviceOwned){auto bus=QDBusConnection::sessionBus();bus.unregisterObject("/AiStation");bus.unregisterService(service);}
    serviceOwned=false;
    for(auto w:corners)if(w){static_cast<DesktopCorner*>(w.data())->restore();delete w;}
    for(auto w:widgets)if(w){static_cast<Cluster*>(w.data())->restoreCalendar();delete w;}
    corners.clear();widgets.clear();
    restoreOemAssistants();
}
void PanelAiStation::syncOemAssistants() {
    for (auto it = hiddenAssistants.begin(); it != hiddenAssistants.end(); ) {
        if (!it.value().widget)
            it = hiddenAssistants.erase(it);
        else
            ++it;
    }
    if (stopping || !hideOemAssistantEnabled()) {
        restoreOemAssistants();
        return;
    }
    for (QWidget *w : QApplication::allWidgets()) {
        if (!isOemAiAssistant(w))
            continue;
        if (!hiddenAssistants.contains(w))
            hiddenAssistants.insert(w, {w, w->minimumSize(), w->maximumSize()});
        if (w->minimumSize() != QSize(0, 0) || w->maximumSize() != QSize(0, 0)) {
            w->setFixedSize(0, 0);
            w->setMaximumSize(0, 0);
        }
        if (w->isVisible())
            w->hide();
    }
}
void PanelAiStation::restoreOemAssistants() {
    for (auto it = hiddenAssistants.cbegin(); it != hiddenAssistants.cend(); ++it) {
        if (QWidget *w = it.value().widget) {
            w->setMinimumSize(it.value().minimum);
            w->setMaximumSize(it.value().maximum);
            w->updateGeometry();
            w->show();
        }
    }
    hiddenAssistants.clear();
}
void PanelAiStation::schedule(){if(!stopping&&!pending.isActive())pending.start();}
void PanelAiStation::attach() {
    if(stopping)return;
    for(auto w:corners)if(w){auto *corner=static_cast<DesktopCorner*>(w.data());
        if(!corner->wrapper()||corner->wrapper()->window()->width()<corner->wrapper()->window()->height()){corner->restore();delete w;}else corner->place();}
    corners.erase(std::remove_if(corners.begin(),corners.end(),[](const QPointer<QWidget> &w){return !w;}),corners.end());
    for(auto w:widgets)if(w&&w->window()->width()<w->window()->height()) {
        static_cast<Cluster*>(w.data())->restoreCalendar();delete w;
    }
    widgets.erase(std::remove_if(widgets.begin(),widgets.end(),[](const QPointer<QWidget> &w){return !w;}),widgets.end());
    for(auto *w:QApplication::allWidgets()) {
        if(w->objectName()=="StartMenuButton"&&w->window()->inherits("UKUIPanel")) {
            if(!w->findChild<QWidget*>("aiStationOrbAccent"))new OrbAccent(w);
            if(!w->findChild<QObject*>("lquiStartOrbFace"))new StartOrbFace(w);
        }
        if(w->objectName()=="ukui-panel_plugin_QFrame_showdesktop"&&w->window()->inherits("UKUIPanel")&&w->window()->width()>=w->window()->height()&&QGuiApplication::platformName()=="xcb") {
            bool moved=false;for(auto corner:corners)if(corner&&static_cast<DesktopCorner*>(corner.data())->wrapper()==w)moved=true;
            if(!moved&&w->layout()&&w->layout()->count()==1) {
                if(w->layout()->itemAt(0)->widget()){auto *corner=new DesktopCorner(w);corners.append(corner);}
            }
        }
        if(w->objectName()!="ukui-panel_plugin_QFrame_calendar"||!w->window()->inherits("UKUIPanel"))continue;
        if(w->window()->width()<w->window()->height()||w->findChild<QWidget*>("aiStationCluster"))continue;
        auto *row=qobject_cast<QBoxLayout *>(w->layout());auto *grid=qobject_cast<QGridLayout *>(w->layout());
        if((!row&&!grid)||w->layout()->count()!=1)continue;
        auto *calendar=w->layout()->itemAt(0)->widget();if(!calendar)continue;
        w->layout()->removeWidget(calendar);
        auto *cluster=new Cluster(calendar,w);
        if(row)row->addWidget(cluster);else grid->addWidget(cluster,0,0);
        widgets.append(cluster);connect(cluster,&QObject::destroyed,this,[this]{schedule();});cluster->show();
    }
    for (auto widget : widgets) {
        if (!widget) continue;
        QRect cornerRect;
        for (auto corner : corners) {
            if (corner && corner->parentWidget() == widget->window() && corner->isVisible()) {
                cornerRect = corner->geometry();
                break;
            }
        }
        static_cast<Cluster *>(widget.data())->reserveDesktopCorner(cornerRect);
    }
    syncOemAssistants();
    const bool hosted=!widgets.isEmpty();
    if(serviceOwned&&!hosted){auto bus=QDBusConnection::sessionBus();bus.unregisterService(service);bus.unregisterObject("/AiStation");serviceOwned=false;}
    if(!serviceOwned&&hosted) {
        auto bus=QDBusConnection::sessionBus();
        if(bus.registerObject("/AiStation",this,QDBusConnection::ExportScriptableSlots)) {
            serviceOwned=bus.registerService(service);if(!serviceOwned)bus.unregisterObject("/AiStation");
        }
    }
}
void PanelAiStation::wireCalendarSchedule(QWidget *item) {
    auto *calendar=scheduleCalendar(item);if(!calendar)return;
    // The OEM double-click and menu slots both dereference an unrelated null
    // editor member. Keep its native row and replace only these edit routes.
    QObject::disconnect(item,SIGNAL(ScheduleClick(QString)),calendar,nullptr);
    QObject::disconnect(item,SIGNAL(EditSchedule(QString)),calendar,nullptr);
    QObject::connect(item,SIGNAL(ScheduleClick(QString)),this,SLOT(onCalendarScheduleEdit(QString)),Qt::UniqueConnection);
    QObject::connect(item,SIGNAL(EditSchedule(QString)),this,SLOT(onCalendarScheduleEdit(QString)),Qt::UniqueConnection);
}
void PanelAiStation::onCalendarScheduleEdit(QString id) {
    auto *item=qobject_cast<QWidget*>(sender());
    using Id=QString(*)(QWidget *);const auto getId=reinterpret_cast<Id>(calendarSymbol(item,"_ZN13schedule_item5getIdEv"));
    if(getId){const auto current=getId(item);if(!current.isEmpty())id=current;}
    if(auto *calendar=scheduleCalendar(item))queueCalendarEdit(calendar,id);
}
void PanelAiStation::queueCalendarEdit(QWidget *calendar,const QString &id) {
    if(!calendar||calendar->property("lquiCalendarEditPending").toBool())return;
    calendar->setProperty("lquiCalendarEditPending",true);QPointer<QWidget> owner(calendar);
    QTimer::singleShot(0,this,[owner,id]{
        if(!owner)return;owner->setProperty("lquiCalendarEditPending",false);
        auto fail=[owner]{if(owner)LiquidPopup::showText(owner->mapToGlobal(QPoint(20,50)),"系统日历编辑入口不可用，已阻止可能导致任务栏退出的操作。",owner,owner->rect());};
        using Factory=void(*)(QWidget *);using Mode=void(*)(QWidget *,int,bool);using Text=void(*)(QWidget *,QString);
        const auto factory=reinterpret_cast<Factory>(calendarSymbol(owner,"_ZN19LunarCalendarWidget15slotAddScheduleEv"));
        const auto mode=reinterpret_cast<Mode>(calendarSymbol(owner,"_ZN13CSchceduleDlg11setPropertyEib"));
        const auto setId=reinterpret_cast<Text>(calendarSymbol(owner,"_ZN13CSchceduleDlg5setIdE7QString"));
        const auto load=reinterpret_cast<Text>(calendarSymbol(owner,"_ZN13CSchceduleDlg15setStatusFromIdE7QString"));
        if(id.isEmpty()||!factory||!mode||!setId||!load){fail();return;}
        QSet<QWidget*> before;
        for(auto *w:QApplication::topLevelWidgets())if(w->inherits("CSchceduleDlg")){
            if(w->property("lquiScheduleEditId").toString()==id){w->show();w->raise();w->activateWindow();return;}
            before.insert(w);
        }
        // Use the OEM's safe dialog factory and ownership/cleanup connections,
        // then apply the same public edit-mode/id loaders used by its edit slot.
        factory(owner);QPointer<QWidget> editor;
        for(auto *w:QApplication::topLevelWidgets())if(w->inherits("CSchceduleDlg")&&!before.contains(w)){editor=w;break;}
        if(!editor){fail();return;}
        mode(editor,0,true);setId(editor,id);load(editor,id);
        editor->setProperty("lquiScheduleEditId",id);editor->show();editor->raise();editor->activateWindow();
    });
}
bool PanelAiStation::eventFilter(QObject *o,QEvent *e) {
    if(o==qApp && e->type()==QEvent::DynamicPropertyChange){
        const auto key=static_cast<QDynamicPropertyChangeEvent*>(e)->propertyName();
        if(key=="liquidDockTemperature" || key=="liquidDockBandwidth" || key=="liquidDockClaudeQuota")
            for(auto w:widgets)if(w)static_cast<Cluster*>(w.data())->syncChannels();
        if(key=="liquidHideOemAssistant")
            syncOemAssistants();
    }
    if(auto *w=qobject_cast<QWidget*>(o)){
        if((e->type()==QEvent::Show || e->type()==QEvent::ShowToParent || e->type()==QEvent::Polish)
            && hideOemAssistantEnabled() && isOemAiAssistant(w)){
            syncOemAssistants();
            schedule();
        }
    }
    auto *calendar=qobject_cast<QWidget*>(o);
    if(calendar&&calendar->inherits("schedule_item")){
        if(e->type()==QEvent::Show||e->type()==QEvent::Polish||e->type()==QEvent::MouseButtonPress){
            wireCalendarSchedule(calendar);QPointer<QWidget> item(calendar);QTimer::singleShot(0,this,[this,item]{if(item)wireCalendarSchedule(item);});
        }
        if(e->type()==QEvent::MouseButtonDblClick){
            wireCalendarSchedule(calendar);
            using Id=QString(*)(QWidget *);const auto getId=reinterpret_cast<Id>(calendarSymbol(calendar,"_ZN13schedule_item5getIdEv"));
            queueCalendarEdit(scheduleCalendar(calendar),getId?getId(calendar):QString());e->accept();return true;
        }
    }
    if(calendar&&calendar->inherits("LunarCalendarWidget")&&e->type()==QEvent::Move&&calendar->isVisible()
        &&!calendar->property("lquiCalendarOpening").toBool()&&!calendar->property("lquiCalendarCorrecting").toBool()){
        const auto target=calendarTarget(calendar);if(target.isValid())positionCalendar(calendar,target.topLeft());
    }
    if(calendar&&calendar->inherits("LunarCalendarWidget")&&e->type()==QEvent::Hide){
        if(auto *motion=calendar->findChild<QVariantAnimation*>("lquiCalendarMotion"))motion->stop();
        calendar->setProperty("lquiCalendarOpening",false);calendar->setWindowOpacity(1);
    }
    if(calendar&&calendar->inherits("LunarCalendarWidget")&&(e->type()==QEvent::Show||e->type()==QEvent::Resize)){
        if(e->type()==QEvent::Show){calendar->setProperty("lquiCalendarOpening",true);calendar->setWindowOpacity(0);}
        if(calendar->property("lquiCalendarPositionQueued").toBool())return false;
        calendar->setProperty("lquiCalendarPositionQueued",true);
        QPointer<QWidget> guard(calendar);QTimer::singleShot(0,this,[guard]{
            if(guard)guard->setProperty("lquiCalendarPositionQueued",false);
            if(!guard||!guard->isVisible())return;
            const auto target=calendarTarget(guard);if(!target.isValid())return;const auto position=target.topLeft();
            const bool opening=guard->property("lquiCalendarOpening").toBool();guard->setProperty("lquiCalendarOpening",false);
            if(!opening){positionCalendar(guard,position);return;}
            // Hide the OEM screen-right placement until its show handler has
            // returned. Keep geometry fixed throughout the opacity transition.
            auto *motion=guard->findChild<QVariantAnimation*>("lquiCalendarMotion");
            if(!motion){motion=new QVariantAnimation(guard);motion->setObjectName("lquiCalendarMotion");}
            motion->stop();motion->disconnect();
            if(LquiEffects::reducedMotion(QSettings(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)+"/ukui/liquid-panel.ini",QSettings::IniFormat).value("appearance/reducedMotion",false).toBool())){
                positionCalendar(guard,position);guard->setWindowOpacity(1);return;
            }
            positionCalendar(guard,position);
            motion->setDuration(150);motion->setStartValue(0.);motion->setEndValue(1.);motion->setEasingCurve(QEasingCurve::OutCubic);
            connect(motion,&QVariantAnimation::valueChanged,guard,[guard](const QVariant &value){
                if(!guard||!guard->isVisible())return;const qreal t=value.toReal();
                guard->setWindowOpacity(t);
            });
            connect(motion,&QVariantAnimation::finished,guard,[guard]{if(guard){const auto target=calendarTarget(guard);if(target.isValid())positionCalendar(guard,target.topLeft());guard->setWindowOpacity(1);}});
            motion->start();
        });
    }

    if((e->type()==QEvent::Show||e->type()==QEvent::ChildPolished||e->type()==QEvent::Polish||e->type()==QEvent::Resize||e->type()==QEvent::Move)
        &&(o->objectName()=="StartMenuButton"||o->objectName()=="ukui-panel_plugin_QFrame_calendar"||o->objectName()=="ukui-panel_plugin_QFrame_showdesktop"||o->inherits("UKUIPanel")))schedule();
    return false;
}
QString PanelAiStation::State() const {
    QJsonArray array;
    for(auto w:widgets)if(w){const QPoint p=w->mapToGlobal(QPoint());auto *cluster=static_cast<Cluster*>(w.data());
        array.append(QJsonObject{{"x",p.x()},{"y",p.y()},{"width",w->width()},{"height",w->height()},{"visible",w->isVisible()},{"samples",cluster->samples}});}
    QJsonArray orbs;
    for(auto *w:QApplication::allWidgets())if(w->objectName()=="aiStationOrb") {
        const QPoint p=w->mapToGlobal(QPoint());orbs.append(QJsonObject{{"x",p.x()},{"y",p.y()},{"width",w->width()},{"height",w->height()},{"visible",w->isVisible()}});
    }
    QJsonArray systemEntries;
    // Read-only identities and coordinates: tray membership can change while
    // testing, so automation must not guess fixed screen pixels.
    const QList<QPair<QString,QString>> trayIds={{"ukui-sidebar","notifications"},{"kylin-nm","wifi"},{"ukui-volume-control-applet-qt","sound"},{"ukui-power-manager-tray","power"},{"ukui-bluetooth","bluetooth"}};
    for(auto *w:QApplication::allWidgets()) {
        if(!w->inherits("StatusNotifierButton")&&!w->inherits("StatusNotifierStorageArrow"))continue;
        QString entry;
        for(const auto &id:trayIds)if(w->accessibleName().endsWith("_"+id.first)){entry=id.second;break;}
        if(w->objectName()=="StatusNotifier_arrowBtn")entry="overflow";
        if(entry.isEmpty())continue;
        const QPoint p=w->mapToGlobal(QPoint());
        systemEntries.append(QJsonObject{{"entry",entry},{"visible",w->isVisible()},{"enabled",w->isEnabled()},
            {"x",p.x()},{"y",p.y()},{"width",w->width()},{"height",w->height()},{"dpr",w->devicePixelRatioF()}});
    }
    QJsonArray edge;
    for(auto w:corners)if(w)edge.append(QJsonObject{{"x",w->x()},{"y",w->y()},{"width",w->width()},{"height",w->height()},{"visible",w->isVisible()}});
    QJsonArray calendars;
    for(auto *w:QApplication::topLevelWidgets())if(w->inherits("LunarCalendarWidget")&&w->isVisible()&&w->windowHandle()){
        const auto r=w->windowHandle()->geometry();calendars.append(QJsonObject{{"x",r.x()},{"y",r.y()},{"width",r.width()},{"height",r.height()},{"dpr",w->devicePixelRatioF()},{"windowId",QString::number(w->winId())}});
    }
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"clusters",array},{"orbs",orbs},{"desktopCorners",edge},{"systemEntries",systemEntries},{"calendars",calendars},{"calendarGeometryRedirects",qApp->property("lquiCalendarGeometryRedirects").toInt()},{"calendarPreloadInherited",qEnvironmentVariable("LD_PRELOAD").contains("liblqui-calendar-geometry-bridge.so")}}).toJson(QJsonDocument::Compact));
}

bool PanelAiStation::OpenPetChat(const QString &character) {
    if(PetEntry::label(character).isEmpty())return false;
    for(auto cluster:widgets)if(cluster&&cluster->isVisible()){
        auto *orb=cluster->findChild<QAbstractButton*>("aiStationOrb");
        if(orb){static_cast<Orb*>(orb)->petChat(character);return true;}
    }
    return false;
}

bool PanelAiStation::PetDrop(const QString &description) {
    if(description.size()>24*1024*1024)return false;
    const auto data=QJsonDocument::fromJson(description.toUtf8()).object();
    QMimeData mime;QList<QUrl> urls;
    for(const auto &value:data.value("files").toArray()) {
        const QString file=value.toString();
        if(QDir::isAbsolutePath(file))urls<<QUrl::fromLocalFile(file);
    }
    for(const auto &value:data.value("links").toArray()) {
        const QUrl url(value.toString());
        if(url.isValid()&&!url.scheme().isEmpty()&&!urls.contains(url))urls<<url;
    }
    if(!urls.isEmpty())mime.setUrls(urls);
    if(data.contains("text"))mime.setText(data.value("text").toString());
    if(data.contains("image")) {
        const QByteArray bytes=QByteArray::fromBase64(data.value("image").toString().toLatin1());
        QBuffer buffer;buffer.setData(bytes);buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer);const QSize size=reader.size();
        if(!size.isValid()||qint64(size.width())*size.height()>32000000)return false;
        const QImage image=reader.read();if(image.isNull())return false;mime.setImageData(image);
    }
    const QPoint cursor=QCursor::pos();
    const auto *screen=QGuiApplication::screenAt(cursor);
    Orb *target=nullptr;
    for(auto cluster:widgets)if(cluster&&cluster->isVisible()) {
        auto *button=cluster->findChild<QAbstractButton*>("aiStationOrb");if(!button)continue;
        auto *orb=static_cast<Orb*>(button);
        if(!target)target=orb;
        if(QGuiApplication::screenAt(orb->mapToGlobal(orb->rect().center()))==screen){target=orb;break;}
    }
    if(!target)return false;
    const auto manifest=StationDrop::prepare(&mime);
    if(manifest.isEmpty())return false;
    target->petDropMenu(manifest,cursor);return true;
}

bool PanelAiStation::OpenCalendar(){
    for(auto *widget:QApplication::allWidgets())if(widget->property("stationMinimalClock").toBool())
        return LquiCalendar::open(QRect(widget->mapToGlobal(QPoint()),widget->size()));
    return false;
}
