#include "PanelDockCompat.h"
#include "PanelLayoutCompat.h"
#include "DockIndicatorState.h"
#include "DockIconPaint.h"
#include "DockHoverBubble.h"
#include "LiquidPopup.h"
#include "TaskbarPinCompat.h"
#include "../../../shared/effects/EffectsPolicy.h"
#include <QApplication>
#include <QGuiApplication>
#include <QCursor>
#include <QEvent>
#include <QAbstractButton>
#include <QBoxLayout>
#include <QDir>
#include <QDynamicPropertyChangeEvent>
#include <QFileInfo>
#include <QLayout>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSet>
#include <QStyle>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QWindow>
#include <QMetaMethod>
#include <QStyleOptionToolButton>
#include <QToolButton>
#include <QMenu>
#include <QWidget>
#include <QVariant>
#include <dlfcn.h>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace {
using SetSize=void (*)(QLayout *,QSize);
SetSize gridSize(){return reinterpret_cast<SetSize>(dlsym(RTLD_DEFAULT,"_ZN4UKUi10GridLayout16setCellFixedSizeE5QSize"));}
bool gridMatches(QLayout *layout,QSize size) {
    using Get=QSize (*)(const QLayout *);
    static const auto minimum=reinterpret_cast<Get>(dlsym(RTLD_DEFAULT,"_ZNK4UKUi10GridLayout15cellMinimumSizeEv"));
    static const auto maximum=reinterpret_cast<Get>(dlsym(RTLD_DEFAULT,"_ZNK4UKUi10GridLayout15cellMaximumSizeEv"));
    return !minimum||!maximum||(minimum(layout)==size&&maximum(layout)==size);
}
void *native(QObject *object,const char *name) {
    if(void *symbol=dlsym(RTLD_DEFAULT,name))return symbol;
    Dl_info info{};if(!object||!dladdr(object->metaObject(),&info)||!info.dli_fname)return nullptr;
    void *module=dlopen(info.dli_fname,RTLD_LAZY|RTLD_NOLOAD);if(!module)return nullptr;
    void *symbol=dlsym(module,name);dlclose(module);return symbol;
}
// V10 returns QVariant by value. V11 returns const QVariant& through WindowProxy::getId().
// The mangled name is identical, so the host ABI has to be detected before the call.
qulonglong taskButtonWindowId(const QWidget *button) {
    if(!button)return 0;
    void *symbol=native(const_cast<QWidget*>(button),"_ZNK14UKUITaskButton8windowIdEv");
    if(!symbol)return 0;
    static int abi=0;
    if(!abi){
        abi=1;
        Dl_info info{};
        if(dladdr(symbol,&info)&&info.dli_fname){
            void *module=dlopen(info.dli_fname,RTLD_LAZY|RTLD_NOLOAD);
            if(!module)module=dlopen(info.dli_fname,RTLD_LAZY|RTLD_LOCAL);
            if(module){
                if(dlsym(module,"_ZNK11WindowProxy5getIdEv"))abi=2;
                dlclose(module);
            }
        }
        if(abi==1&&dlsym(RTLD_DEFAULT,"_ZNK11WindowProxy5getIdEv"))abi=2;
    }
    if(abi==2){
        const auto *id=reinterpret_cast<const QVariant *(*)(const QWidget*)>(symbol)(button);
        return id?id->toULongLong():0;
    }
    return reinterpret_cast<QVariant (*)(const QWidget*)>(symbol)(button).toULongLong();
}
constexpr int trayQuietMs=2200; // blank frames in an uninterrupted reminder are about 1s apart
constexpr int flashHalfPeriodMs=500;
constexpr int messageDurationMs=6*flashHalfPeriodMs;

bool isWeChat(const QString &id) {
    const QString name=id.trimmed().toLower();
    return name=="wechat" || name=="weixin" || name=="com.tencent.wechat" || name=="com.tencent.weixin" || name==QStringLiteral("微信");
}
bool isBlankIcon(const QIcon &icon) {
    const QImage frame=icon.pixmap(16,16).toImage().convertToFormat(QImage::Format_ARGB32);
    if(frame.isNull())return false;
    for(int y=0;y<frame.height();++y) {
        const auto *pixels=reinterpret_cast<const QRgb *>(frame.constScanLine(y));
        for(int x=0;x<frame.width();++x)if(qAlpha(pixels[x]))return false;
    }
    return true;
}
bool descendant(QWidget *w,QWidget *parent){for(;w;w=w->parentWidget())if(w==parent)return true;return false;}
bool isThumbnailPreviewVisible() {
    for(QWindow *win:QGuiApplication::topLevelWindows()){
        if(!win||!win->isVisible())continue;
        const QByteArray cls=win->metaObject()->className();
        if(win->inherits("ThumbnailView")||cls.contains("Thumbnail")||cls.contains("Preview"))
            return true;
    }
    return false;
}
bool isTrayOrSystemControl(QWidget *w,QWidget *panel) {
    for(QWidget *cand=w;cand;cand=cand->parentWidget()){
        if(cand->objectName()==QLatin1String("aiStationReadout")
            ||cand->property("stationMinimalClock").toBool()
            ||cand->objectName()==QLatin1String("aiStationOrb")
            ||cand->inherits("StartMenuButton")
            ||cand->objectName()==QLatin1String("StartMenuButton")
            ||cand->inherits("StatusNotifierStorageArrow")
            ||cand->inherits("UKUITaskBar"))
            return false;
        if(cand->inherits("StatusNotifierButton")
            ||cand->objectName().startsWith(QLatin1String("StatusNotifier_"))
            ||cand->inherits("StatusNotiferScrollArea")
            ||cand->objectName()==QLatin1String("liquidTrayArrow")
            ||cand->objectName()==QLatin1String("liquidTrayOverflow")
            ||cand->objectName()==QLatin1String("liquidSystemCapsule"))
            return true;
        if(cand==panel)break;
    }
    return false;
}
void dismissCustomToolTip(QWidget *tip,bool &guard) {
    if(!tip||guard)return;
    guard=true;
    using HideTip=void (*)(QWidget *);
    if(auto hideTip=reinterpret_cast<HideTip>(native(tip,"_ZN13CustomToolTip7hideTipEv")))
        hideTip(tip);
    tip->hide();
    guard=false;
}
qreal indicatorTargetWidth(int windows,bool active) {
    if(windows<=0)return 0.;
    if(windows==1)return active?10.:4.;
    return active?14.:10.;
}
QColor mixRgb(const QColor &a,const QColor &b,qreal t) {
    t=qBound(0.,t,1.);
    return QColor(qRound(a.red()+(b.red()-a.red())*t),qRound(a.green()+(b.green()-a.green())*t),qRound(a.blue()+(b.blue()-a.blue())*t));
}

}

namespace DockLayout {
double advance(double value,double target,double dt,double tau) {
    if(std::abs(target-value)<=.0001)return target;
    const double next=target-(target-value)*std::exp(-std::clamp(dt,0.,1./30)/std::max(.0001,tau));
    return std::abs(target-next)<=.0001?target:next;
}
}

PanelDockCompat::PanelDockCompat(QWidget *panel):QObject(panel),m_panel(panel) {
    setObjectName("liquidPanelDockCompat");
    m_pending.setSingleShot(true);m_frame.setSingleShot(true);
    m_frame.setTimerType(Qt::PreciseTimer);
    connect(&m_pending,&QTimer::timeout,this,&PanelDockCompat::apply);
    connect(&m_frame,&QTimer::timeout,this,&PanelDockCompat::frame);
    m_messageClock.start();
    connect(&m_weChatBadge,&WeChatBadge::increased,this,[this]{
        if(syncMessageFocus() || !m_managed)return;
        // The client's count can rise before its first transparent tray frame.
        // Join the two signals in either order during the same alert episode.
        if(m_recentWeChatAlert.isValid() && m_recentWeChatAlert.elapsed()<trayQuietMs)
            startMessageReminder("wechat");
        else m_pendingBadgeRise.start();
    });
    connect(&m_lanxinTray,&LanxinTray::reminder,this,[this]{startMessageReminder("cn.lanxin");});
    connect(&m_lanxinTray,&LanxinTray::exporterGone,this,[this]{clearMessageReminder("cn.lanxin");});
    connect(&m_windowFocus,&DockWindowFocus::focusChanged,this,[this]{syncMessageFocus();});
    connect(&m_windowFocus,&DockWindowFocus::windowAttentionRequested,this,[this](qulonglong window,const QStringList &classes) {
        // A hidden chat window may temporarily be absent from the OEM group's window list.
        for(const auto &name:classes) {
            if(isWeChat(name)){startMessageReminder("wechat");return;}
            if(name=="cn.lanxin"){startMessageReminder(name);return;}
        }
        for(const auto &group:m_groups)if(window && group.windows.contains(window)) {
            startMessageReminder(group.appId);
            break;
        }
    });
    m_messageFlash.setSingleShot(true);
    m_messageFlash.setTimerType(Qt::PreciseTimer);
    connect(&m_messageFlash,&QTimer::timeout,this,&PanelDockCompat::advanceMessageReminder);
    qApp->installEventFilter(this);
    for(auto *widget:QApplication::allWidgets())watchTrayButton(widget);
    connect(qApp,&QGuiApplication::focusWindowChanged,this,[this]{for(const auto &group:m_groups)for(auto button:group.buttons)if(button)button->update();});
    auto systemSelf=reinterpret_cast<QObject *(*)()>(dlsym(RTLD_DEFAULT,"_ZN13KWindowSystem4selfEv"));
    if(systemSelf)if(auto *system=systemSelf())for(int i=0;i<system->metaObject()->methodCount();++i){
        const auto signal=system->metaObject()->method(i);
        if(signal.methodType()==QMetaMethod::Signal&&signal.name()=="activeWindowChanged")
            connect(system,signal,this,metaObject()->method(metaObject()->indexOfSlot("updateActiveGroup()")),Qt::QueuedConnection);
    }
    schedule();
}
void PanelDockCompat::watchTrayButton(QWidget *widget) {
    if(!widget->inherits("StatusNotifierButton") || widget->metaObject()->indexOfSignal("paramReady()")<0)return;
    // The native SNI host emits paramReady after applying each new icon, even
    // for items in the closed overflow popup. Its existing D-Bus fetch suffices.
    connect(widget,SIGNAL(paramReady()),this,SLOT(trayIconReady()),Qt::UniqueConnection);
    updateTrayAttention(qobject_cast<QAbstractButton *>(widget));
}
void PanelDockCompat::trayIconReady() {
    updateTrayAttention(qobject_cast<QAbstractButton *>(sender()));
}
void PanelDockCompat::updateTrayAttention(QAbstractButton *tray) {
    if(!tray)return;
    QString trayId=tray->property("liquidTraySortId").toString();
    if(trayId.isEmpty())trayId=tray->accessibleName().section("QToolButton_",-1);
    using GetStatus=int (*)(QWidget *);
    const auto status=reinterpret_cast<GetStatus>(native(tray,"_ZN20StatusNotifierButton9getStatusEv"));
    if(status) {
        const bool needsAttention=status(tray)==2;
        const auto previous=m_trayNeedsAttention.constFind(tray);
        const bool rising=previous!=m_trayNeedsAttention.cend() && !previous.value() && needsAttention;
        if(previous==m_trayNeedsAttention.cend())
            connect(tray,&QObject::destroyed,this,[this,tray]{m_trayNeedsAttention.remove(tray);});
        m_trayNeedsAttention.insert(tray,needsAttention);
        if(rising)notificationReceived(trayId);
    }
    if(!isWeChat(trayId) && !isWeChat(tray->accessibleName().section("QToolButton_",-1)))return;
    // Establish a baseline when a tray item is first attached. Ongoing icon
    // animation can predate the panel or a WeChat restart.
    if(m_weChatTray!=tray) {
        disconnect(m_trayDestroyed);
        m_weChatTray=tray;
        m_trayDestroyed=connect(tray,&QObject::destroyed,this,[this]{
            m_lastWeChatBlank.invalidate();m_weChatBurstStart.invalidate();
            m_recentWeChatAlert.invalidate();m_pendingBadgeRise.invalidate();
            m_weChatTray.clear();syncWeChatBadgeSource();
            clearMessageReminder("wechat");
        });
        m_weChatBurstStart.invalidate();
        m_weChatForeground=appForeground("wechat");
        m_recentWeChatAlert.invalidate();m_pendingBadgeRise.invalidate();
        m_weChatBadge.resample(true);syncWeChatBadgeSource();
        m_lastWeChatBlank.start();
        return;
    }
    const bool blank=isBlankIcon(tray->icon());
    if(syncMessageFocus()) {
        if(blank)m_lastWeChatBlank.start();
        m_weChatBurstStart.invalidate();
        return;
    }
    // Qualify one complete blank -> visible transition after a quiet gap.
    // Writes for muted chats and subsequent frames in the same alert are silent.
    if(blank) {
        m_recentWeChatAlert.start();
        if(m_pendingBadgeRise.isValid()) {
            const bool recent=m_pendingBadgeRise.elapsed()<trayQuietMs;
            m_pendingBadgeRise.invalidate();
            if(recent)startMessageReminder("wechat");
        }
        const auto gap=m_lastWeChatBlank.restart();
        if(gap>=trayQuietMs)m_weChatBurstStart.start();
    }else if(!tray->icon().isNull() && m_weChatBurstStart.isValid()) {
        const bool complete=m_weChatBurstStart.elapsed()<1500;
        m_weChatBurstStart.invalidate();
        if(complete && !m_weChatBadge.available())startMessageReminder("wechat");
    }
}
void PanelDockCompat::syncWeChatBadgeSource() {
    bool present=!m_weChatTray.isNull();
    if(!present)for(const auto &g:m_groups)if(g.appId=="wechat")
        for(auto window:g.windows)if(window){present=true;break;}
    m_weChatBadge.setRunning(m_managed && present);
}
QString PanelDockCompat::appId(QWidget *group) {
    QString path=group->objectName();
    if(path.startsWith("UKUITaskGroup-"))path.remove(0,sizeof("UKUITaskGroup-")-1);
    QString id=QFileInfo(path).fileName().toLower();
    if(id.endsWith(".desktop"))id.chop(8);
    if(id.isEmpty())id=group->accessibleName().section('_',-1).toLower();
    if(isWeChat(id))id="wechat";
    if(id.isEmpty() || m_appAliases.contains(id))return id;
    QStringList aliases{id};
    if(QDir::isAbsolutePath(path) && path.endsWith(".desktop",Qt::CaseInsensitive)) {
        const auto entry=TaskbarPin::desktopEntry(path);
        for(auto it=entry.cbegin();it!=entry.cend();++it) {
            if(it.key()=="Name" || it.key()=="StartupWMClass" || it.key().startsWith("Name["))
                aliases.append(it.value().trimmed().toLower());
        }
    }
    if(id=="wechat")aliases<<QStringLiteral("微信")<<"weixin"<<"com.tencent.wechat"<<"com.tencent.weixin";
    aliases.removeAll(QString());aliases.removeDuplicates();
    m_appAliases.insert(id,aliases);
    return id;
}
QString PanelDockCompat::displayNameForGroup(QWidget *group, QWidget *button)
{
    if(group){
        QString path=group->objectName();
        if(path.startsWith("UKUITaskGroup-"))path.remove(0,sizeof("UKUITaskGroup-")-1);
        if(path.endsWith(".desktop",Qt::CaseInsensitive)){
            QString name=m_displayNames.value(path);
            if(name.isEmpty()){
                const auto entry=TaskbarPin::desktopEntry(path);
                name=entry.value("Name[zh_CN]").trimmed();
                if(name.isEmpty())name=entry.value("Name[zh]").trimmed();
                if(name.isEmpty())name=entry.value("Name").trimmed();
                if(!name.isEmpty())m_displayNames.insert(path,name);
            }
            if(!name.isEmpty())return name;
        }
    }
    if(button){
        if(auto *abstract=qobject_cast<QAbstractButton*>(button)){
            QString text=abstract->text().trimmed();
            text.remove(QLatin1Char('&'));
            if(!text.isEmpty())return text;
        }
        const QString tip=button->toolTip().trimmed();
        if(!tip.isEmpty())return tip;
    }
    return group?appId(group):QString();
}
QWidget *PanelDockCompat::bubbleTarget(QWidget *widget, QString *titleOut, int *windowsOut)
{
    if(!widget||!m_panel)return nullptr;
    for(QWidget *cand=widget;cand;cand=cand->parentWidget()){
        if(!descendant(cand,m_panel))break;
        if(m_managed&&m_bar&&descendant(cand,m_bar)&&cand->inherits("UKUITaskButton")&&cand->property("liquidDockIconSize").toInt()>0){
            QWidget *group=cand->parentWidget();
            while(group&&!group->inherits("UKUITaskGroup"))group=group->parentWidget();
            if(titleOut)*titleOut=displayNameForGroup(group,cand);
            if(windowsOut)*windowsOut=cand->property("liquidDockWindows").toInt();
            return cand;
        }
        if(m_managed&&m_bar&&descendant(cand,m_bar)&&cand->inherits("UKUITaskGroup")){
            for(auto *btn:cand->findChildren<QAbstractButton*>()){
                if(btn->inherits("UKUITaskButton")&&!btn->isHidden()&&btn->property("liquidDockIconSize").toInt()>0){
                    if(titleOut)*titleOut=displayNameForGroup(cand,btn);
                    if(windowsOut)*windowsOut=btn->property("liquidDockWindows").toInt();
                    return btn;
                }
            }
        }
        if(cand->inherits("StartMenuButton")||cand->objectName()==QLatin1String("StartMenuButton")||cand->objectName()==QLatin1String("aiStationStart")){
            if(titleOut)*titleOut=QStringLiteral("开始菜单");
            if(windowsOut)*windowsOut=0;
            return cand;
        }
        if(cand->objectName()==QLatin1String("aiStationReadout")){
            if(titleOut){
                QString tip=cand->toolTip().trimmed();
                tip.replace(QLatin1Char('\n'),QStringLiteral(" · "));
                *titleOut=tip.isEmpty()?QStringLiteral("温度、峰值与上下行网速"):tip;
            }
            if(windowsOut)*windowsOut=0;
            return cand;
        }
        if(cand->property("stationMinimalClock").toBool()){
            if(titleOut)*titleOut=QStringLiteral("日历 · 待办 · 农历");
            if(windowsOut)*windowsOut=0;
            return cand;
        }
        if(cand->inherits("StatusNotifierStorageArrow")){
            if(titleOut){
                const QString tip=cand->toolTip().trimmed();
                *titleOut=tip.isEmpty()?QStringLiteral("展开隐藏图标"):tip;
            }
            if(windowsOut)*windowsOut=0;
            return cand;
        }
        if(cand->objectName()==QLatin1String("aiStationOrb")){
            if(titleOut)*titleOut=QStringLiteral("AI 小站");
            if(windowsOut)*windowsOut=0;
            return cand;
        }
        if(cand==m_panel)break;
    }
    return nullptr;
}
void PanelDockCompat::suppressNativeCustomToolTips()
{
    for(auto *top:QApplication::topLevelWidgets()){
        if(top&&top->inherits("CustomToolTip")&&(top->isVisible()||!top->isHidden()))
            dismissCustomToolTip(top,m_hidingNativeTip);
    }
}
void PanelDockCompat::hideBubbleNow()
{
    if(m_bubble)m_bubble->hideImmediate();
    LiquidPopup::hideTextImmediate();
}
bool PanelDockCompat::handleBubbleEvent(QObject *object, QEvent *event)
{
    auto *w=qobject_cast<QWidget*>(object);
    if(!w||w==m_bubble)return false;
    if(w->inherits("CustomToolTip")){
        if(m_hidingNativeTip)return false;
        const auto t=event->type();
        if(t==QEvent::Show||t==QEvent::ShowToParent||t==QEvent::Move||t==QEvent::Paint){
            auto allowCustomTipHere=[this](){
                QWidget *under=QApplication::widgetAt(QCursor::pos());
                return under&&isTrayOrSystemControl(under,m_panel)
                    &&bubbleTarget(under,nullptr,nullptr)==nullptr
                    &&!(m_bar&&descendant(under,m_bar));
            };
            if(!allowCustomTipHere()){
                if(t==QEvent::Show||t==QEvent::ShowToParent){
                    // Never call hide() synchronously inside QEvent::Show: Qt 5.12 can leave
                    // WA_WState_Visible=1 && WA_WState_Hidden=1, making later hide() a no-op.
                    m_hidingNativeTip=true;
                    w->move(-10000,-10000);
                    m_hidingNativeTip=false;
                    QPointer<QWidget> tip(w);
                    QTimer::singleShot(0,w,[this,tip]{
                        if(!tip||m_hidingNativeTip)return;
                        QWidget *under=QApplication::widgetAt(QCursor::pos());
                        const bool allowTray=under&&isTrayOrSystemControl(under,m_panel)
                            &&bubbleTarget(under,nullptr,nullptr)==nullptr
                            &&!(m_bar&&descendant(under,m_bar));
                        if(!allowTray)dismissCustomToolTip(tip,m_hidingNativeTip);
                    });
                }else if(t==QEvent::Paint||(t==QEvent::Move&&w->isVisible()&&!w->isHidden())){
                    dismissCustomToolTip(w,m_hidingNativeTip);
                }
                event->accept();
                return true;
            }
        }
        return false;
    }
    if(event->type()==QEvent::Show&&w->isWindow()){
        const QByteArray cls=w->metaObject()->className();
        if(w->objectName()==QLatin1String("liquidTrayOverflow")||qobject_cast<QMenu*>(w)
            ||cls.contains("Preview")||cls.contains("GroupPopup")||(w->inherits("UKUITaskGroup")&&w->isWindow()))
            hideBubbleNow();
        return false;
    }
    switch(event->type()){
    case QEvent::Enter:
    case QEvent::HoverEnter:
    case QEvent::MouseMove:
        if(QApplication::mouseButtons()!=Qt::NoButton||QApplication::activePopupWidget()!=nullptr||isThumbnailPreviewVisible()){
            hideBubbleNow();
        }else{
            QWidget *probe=w;
            if(event->type()==QEvent::MouseMove){
                if(QWidget *hit=QApplication::widgetAt(static_cast<QMouseEvent*>(event)->globalPos()))
                    probe=hit;
            }
            QString title;int windows=0;
            if(QWidget *target=bubbleTarget(probe,&title,&windows)){
                target->setMouseTracking(true);
                const bool recentlyClicked=m_bubbleClickSuppress.isValid()&&m_bubbleClickSuppress.elapsed()<250;
                if(target!=m_suppressedBubbleTarget&&!recentlyClicked)m_suppressedBubbleTarget.clear();
                if(target==m_suppressedBubbleTarget||recentlyClicked)break;
                LiquidPopup::hideTextImmediate();
                suppressNativeCustomToolTips();
                if(!m_bubble)m_bubble=new DockHoverBubble();
                m_bubble->showFor(m_panel,QRect(target->mapToGlobal(QPoint()),target->size()),title,windows,decorativeMotion(),target);
            }else if(w==m_panel||descendant(w,m_panel)){
                if(m_suppressedBubbleTarget&&(!m_bubbleClickSuppress.isValid()||m_bubbleClickSuppress.elapsed()>=450))
                    m_suppressedBubbleTarget.clear();
                QWidget *under=QApplication::widgetAt(QCursor::pos());
                if(m_bubble&&m_bubble->isVisible()&&(!under||!bubbleTarget(under,nullptr,nullptr)))
                    m_bubble->scheduleHide();
            }
        }
        break;
    case QEvent::Leave:
        if(m_suppressedBubbleTarget&&(w==m_suppressedBubbleTarget||object==m_panel)
            &&(!m_bubbleClickSuppress.isValid()||m_bubbleClickSuppress.elapsed()>=450))
            m_suppressedBubbleTarget.clear();
        if(m_bubble){
            QString title;int windows=0;
            if(object==m_panel||bubbleTarget(w,&title,&windows)){
                QWidget *under=QApplication::widgetAt(QCursor::pos());
                if(!under||!bubbleTarget(under,nullptr,nullptr))
                    m_bubble->scheduleHide();
            }
        }
        break;
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease:
    case QEvent::MouseButtonDblClick:
    case QEvent::ContextMenu:
        if(w==m_panel||descendant(w,m_panel)){
            hideBubbleNow();
            if(QWidget *target=bubbleTarget(w,nullptr,nullptr))m_suppressedBubbleTarget=target;
            m_bubbleClickSuppress.start();
        }
        break;
    case QEvent::DragEnter:
    case QEvent::Wheel:
    case QEvent::WindowDeactivate:
        if(w==m_panel||descendant(w,m_panel))hideBubbleNow();
        break;
    case QEvent::Hide:
        if(object==m_panel)hideBubbleNow();
        else{
            QString title;int windows=0;
            if(bubbleTarget(w,&title,&windows))hideBubbleNow();
        }
        break;
    default:break;
    }
    return false;
}
void PanelDockCompat::notificationReceived(const QString &application) {
    QString label=application.trimmed().toLower();
    if(label.endsWith(".desktop"))label.chop(8);
    if(isWeChat(label)){startMessageReminder("wechat");return;}
    QSet<QString> matches;
    for(const auto &g:m_groups) {
        if(g.appId==label){startMessageReminder(label);return;}
        if(m_appAliases.value(g.appId).contains(label))matches.insert(g.appId);
    }
    if(matches.size()==1)startMessageReminder(*matches.constBegin());
}
bool PanelDockCompat::appForeground(const QString &id) const {
    QVector<qulonglong> windows;
    for(const auto &g:m_groups)if(g.appId==id)windows+=g.windows;
    QStringList aliases=m_appAliases.value(id);
    if(aliases.isEmpty() && id=="wechat")aliases=QStringList{"wechat","weixin","com.tencent.wechat","com.tencent.weixin"};
    if(aliases.isEmpty() && id=="cn.lanxin")aliases=QStringList{"cn.lanxin","lanxin",QStringLiteral("蓝信")};
    return m_windowFocus.foreground(aliases,windows);
}
void PanelDockCompat::clearMessageReminder(const QString &id) {
    if(m_reminders.remove(id))advanceMessageReminder();
}
bool PanelDockCompat::syncMessageFocus() {
    const bool front=appForeground("wechat");
    if(front!=m_weChatForeground) {
        m_weChatForeground=front;
        // Keep the last foreground count on blur: the first background sample
        // may already include a message received immediately after minimizing.
        m_weChatBadge.resample(front);
        m_recentWeChatAlert.invalidate();m_pendingBadgeRise.invalidate();
        m_weChatBurstStart.invalidate();
        if(m_weChatTray)m_lastWeChatBlank.start();
    }
    bool changed=false;
    for(auto it=m_reminders.begin();it!=m_reminders.end();) {
        const bool foreground=(it.key()=="wechat" && m_weChatTray) ? front : appForeground(it.key());
        if(foreground) {
            it=m_reminders.erase(it);
            changed=true;
        }else ++it;
    }
    if(changed)advanceMessageReminder();
    return front;
}
void PanelDockCompat::startMessageReminder(const QString &id) {
    if(id.isEmpty() || appForeground(id))return;
    auto &reminder=m_reminders[id];
    const auto now=m_messageClock.elapsed();
    // Window, tray and count events for one arrival may be slightly staggered.
    if(id=="wechat" && reminder.start>=0 && now<reminder.deadline)return;
    if(reminder.start<0){reminder.startsLit=!reminder.lit;reminder.start=now;}
    reminder.deadline=now+messageDurationMs;
    advanceMessageReminder();
}
void PanelDockCompat::advanceMessageReminder() {
    const auto now=m_messageClock.elapsed();
    const bool reduced=m_panel && m_panel->property("liquidDockReducedMotion").toBool();
    int next=0;
    for(auto &r:m_reminders) {
        const qint64 remaining=r.deadline-now;
        if(r.start<0 || remaining<=0){r.start=-1;r.lit=true;continue;}
        const auto age=now-r.start;
        r.lit=reduced || (((age/flashHalfPeriodMs)%2==0)==r.startsLit);
        const int delay=reduced?int(remaining):qMin(int(remaining),flashHalfPeriodMs-int(age%flashHalfPeriodMs));
        next=next?qMin(next,delay):delay;
    }
    refreshTrayAttention();
    if(next)m_messageFlash.start(next);else m_messageFlash.stop();
}
void PanelDockCompat::refreshTrayAttention() {
    if(!m_panel || !m_managed)return;
    for(const auto &group:m_groups) {
        const bool lit=m_reminders.value(group.appId).lit;
        for(auto button:group.buttons)if(button) {
            const QVariant current=button->property("liquidDockTrayAttention");
            if(current.isValid() && current.toBool()==lit)continue;
            button->setProperty("liquidDockTrayAttention",lit);button->update();
        }
    }
}
void PanelDockCompat::updateActiveGroup(){syncMessageFocus();for(const auto &group:m_groups)for(auto button:group.buttons)if(button)button->update();}
PanelDockCompat::~PanelDockCompat(){delete m_bubble;if(qApp)qApp->removeEventFilter(this);}
bool PanelDockCompat::enabled() const {
    return m_panel&&m_panel->property("liquidDockEnabled").toBool()&&m_panel->width()>m_panel->height();
}
void PanelDockCompat::schedule(){if(!m_applying&&!m_pending.isActive())m_pending.start(0);}
bool PanelDockCompat::decorativeMotion() const {
    return m_panel&&!m_panel->property("liquidDockReducedMotion").toBool()&&LquiEffects::decorativeFrames();
}
PanelDockCompat::Indicator &PanelDockCompat::indicatorFor(QAbstractButton *button) {
    auto it=m_indicators.find(button);
    if(it==m_indicators.end()){
        connect(button,&QObject::destroyed,this,[this,button]{m_indicators.remove(button);});
        it=m_indicators.insert(button,Indicator{});
    }
    return it.value();
}
bool PanelDockCompat::advanceIndicators(qreal dt) {
    bool moving=false;
    const bool motion=decorativeMotion();
    for(auto it=m_indicators.begin();it!=m_indicators.end();){
        if(!it.key()){it=m_indicators.erase(it);continue;}
        auto &anim=it.value();
        const qreal width=motion?DockLayout::advance(anim.width,anim.targetWidth,dt,.075):anim.targetWidth;
        const qreal mix=motion?DockLayout::advance(anim.mix,anim.targetMix,dt,.075):anim.targetMix;
        const bool settled=qAbs(width-anim.targetWidth)<.05&&qAbs(mix-anim.targetMix)<.05;
        const qreal nextW=settled?anim.targetWidth:width,nextM=settled?anim.targetMix:mix;
        if(nextW!=anim.width||nextM!=anim.mix){anim.width=nextW;anim.mix=nextM;it.key()->update();}
        moving|=!settled;
        ++it;
    }
    return moving;
}
void PanelDockCompat::remember(QWidget *w) {
    if(m_saved.contains(w))return;
    auto *b=qobject_cast<QAbstractButton*>(w);
    m_saved.insert(w,{w->minimumSize(),w->maximumSize(),b?b->iconSize():QSize(),w->style(),w->property("doNotAnimate"),w->property("useIconHighlightEffect"),w->testAttribute(Qt::WA_NoSystemBackground)});
    connect(w,&QObject::destroyed,this,[this,w]{m_saved.remove(w);schedule();});
}
void PanelDockCompat::attach() {
    if(m_bar||!m_panel||!gridSize())return;
    for(auto *bar:m_panel->findChildren<QScrollArea*>()) {
        if(!bar->inherits("UKUITaskBar")||!bar->widget()||!bar->widget()->layout())continue;
        if(QByteArray(bar->widget()->layout()->metaObject()->className())!="UKUi::GridLayout")continue;
        auto *container=bar->parentWidget();auto *box=qobject_cast<QBoxLayout*>(container->layout());
        auto *pages=container->findChild<QWidget*>("TaskBar_KButtonBox");if(!box||!pages)continue;
        m_bar=bar;m_container=container;m_content=bar->widget();m_pages=pages;
        // The host Plugin wrapper receives panel::realigned(), not the
        // taskbar's private implementation object. Gate only this connection:
        // otherwise every compact-layout repair invokes the OEM layout again.
        auto *owner=container->parentWidget();
        if(owner&&owner->inherits("Plugin")&&m_panel->inherits("UKUIPanel")
            &&m_panel->metaObject()->indexOfSignal("realigned()")>=0) {
            auto fn=reinterpret_cast<void (*)(QWidget*)>(native(owner,"_ZN6Plugin7realignEv"));
            if(fn) {
                const auto connection=connect(m_panel,SIGNAL(realigned()),this,SLOT(nativePanelRealigned()));
                if(connection&&disconnect(m_panel,SIGNAL(realigned()),owner,nullptr)){m_nativeOwner=owner;m_nativeRealign=fn;}
                else disconnect(connection);
            }
        }
        m_containerSpacing=box->spacing();
        m_contentMinimum=m_content->minimumSize();m_contentMaximum=m_content->maximumSize();m_pagesMinimum=pages->minimumSize();m_pagesMaximum=pages->maximumSize();
        m_pagesOffscreen=pages->testAttribute(Qt::WA_DontShowOnScreen);m_pagesEnabled=pages->isEnabled();
        remember(bar);
        m_horizontalPolicy=bar->horizontalScrollBarPolicy();m_verticalPolicy=bar->verticalScrollBarPolicy();
        break;
    }
}
void PanelDockCompat::nativePanelRealigned() {
    if(!m_panel||!m_nativeOwner||!m_nativeRealign||m_nativeForwarding)return;
    const QSize panelSize=m_panel->size(),containerSize=m_container?m_container->size():QSize();
    const qreal dpr=m_panel->devicePixelRatioF();const int direction=int(m_panel->layoutDirection());
    const QVariant position=m_panel->property("position");
    if(m_managed&&panelSize==m_nativePanelSize&&containerSize==m_nativeContainerSize
        &&qFuzzyCompare(dpr,m_nativeDpr)&&direction==m_nativeDirection&&position==m_nativePosition)return;
    m_nativePanelSize=panelSize;m_nativeContainerSize=containerSize;m_nativeDpr=dpr;m_nativeDirection=direction;m_nativePosition=position;
    m_nativeForwarding=true;m_nativeRealign(m_nativeOwner);m_nativeForwarding=false;
    if(m_managed)apply();
}
void PanelDockCompat::apply() {
    if(!m_panel)return;
    if(!enabled()){restore();return;}
    attach();if(!m_bar||!m_content||!m_container||!m_pages)return;
    // Only a task-button interaction may own the native drag layout. A
    // launcher press can also trigger OEM realign(); deferring *all* mouse
    // presses lets native square-cell positions reach a visible paint frame.
    if(QApplication::mouseButtons()!=Qt::NoButton){
        for(auto *grab=QWidget::mouseGrabber();grab;grab=grab->parentWidget())if(grab->inherits("UKUITaskButton"))return;
        for(auto *button:m_bar->findChildren<QAbstractButton*>())if(button->inherits("UKUITaskButton")&&button->isDown())return;
    }
    QVector<Group> groups;int count=0,preferred=0;
    auto *layout=m_content->layout();
    for(int i=0;i<layout->count();++i) {
        auto *w=layout->itemAt(i)->widget();if(!w||!w->inherits("UKUITaskGroup")||w->isHidden())continue;
        Group group;group.widget=w;
        if(!w->layout()||QByteArray(w->layout()->metaObject()->className())!="UKUi::GridLayout")return;
        for(int j=0;j<w->layout()->count();++j) {
            auto *button=qobject_cast<QAbstractButton*>(w->layout()->itemAt(j)->widget());
            if(!button||!button->inherits("UKUITaskButton"))continue;
            const bool collapsed=button->property("liquidDockCollapsed").toBool();
            auto onDesktop=reinterpret_cast<bool (*)(QWidget*)>(native(button,"_ZN14UKUITaskButton18isOnCurrentDesktopEv"));
            if(button->isHidden()&&!collapsed)continue;
            if(collapsed&&onDesktop&&!onDesktop(button))continue;
            if(auto *tool=qobject_cast<QToolButton*>(button))if(tool->toolButtonStyle()!=Qt::ToolButtonIconOnly){restore();return;}
            remember(button);preferred=qMax(preferred,m_saved.value(button).icon.width());group.buttons.append(button);
        }
        if(!group.buttons.isEmpty()){
            // Keep the host's group and every window button alive: its hover
            // preview, context menu and window switching still own all IDs.
            QVector<qulonglong> ids;for(auto b:group.buttons)ids.append(taskButtonWindowId(b));
            group.appId=appId(w);group.windows=ids;
            const int windows=DockIndicator::state(ids,0).windows;
            auto leader=group.buttons.first();
            for(auto b:group.buttons){
                const bool hide=b!=leader;
                if(b->property("liquidDockCollapsed").toBool()!=hide)b->setProperty("liquidDockCollapsed",hide);
                if(hide&&!b->isHidden())b->hide();
            }
            if(leader->isHidden())leader->show();
            if(leader->property("liquidDockWindows").toInt()!=windows){leader->setProperty("liquidDockWindows",windows);leader->update();}
            group.buttons={leader};++count;remember(w);groups.append(group);
        }
    }
    const auto margins=m_container->layout()->contentsMargins();
    const int fullWidth=qMax(1,m_container->width()-margins.left()-margins.right());
    const int height=m_bar->height();preferred=qBound(20,preferred?preferred:32,qMax(20,int(height/1.4)));
    if(m_accessoryWidth<0||!m_panel->property("liquidDockResizing").toBool())m_accessoryWidth=m_panel->width()-fullWidth;
    if(auto *compat=m_panel->findChild<PanelLayoutCompat*>(QString(),Qt::FindDirectChildrenOnly))
        compat->setDockContentLength(m_accessoryWidth+DockLayout::solve(count,100000,preferred).content);
    auto metrics=DockLayout::solve(count,fullWidth,preferred);
    bool same=m_managed&&m_lastWidth==fullWidth&&m_lastHeight==height&&m_metrics.icon==metrics.icon&&m_metrics.content==metrics.content&&m_groups.size()==groups.size()
        &&gridMatches(layout,QSize(metrics.cell,height));
    if(same)for(int i=0;i<groups.size();++i){
        if(m_groups[i].widget!=groups[i].widget||m_groups[i].buttons!=groups[i].buttons || m_groups[i].windows!=groups[i].windows || m_groups[i].appId!=groups[i].appId){same=false;break;}
        if(groups[i].widget->width()!=groups[i].buttons.size()*metrics.cell){same=false;break;}
        if(!gridMatches(groups[i].widget->layout(),QSize(metrics.cell,height))){same=false;break;}
        for(auto b:groups[i].buttons)
            if(b->width()!=metrics.cell || b->iconSize().width()!=metrics.icon || !b->testAttribute(Qt::WA_NoSystemBackground)){same=false;break;}
    }
    if(same&&m_content->minimumWidth()==metrics.content&&m_bar->width()==fullWidth&&m_pages->maximumWidth()==0
        &&m_bar->horizontalScrollBarPolicy()==Qt::ScrollBarAlwaysOff&&m_bar->verticalScrollBarPolicy()==Qt::ScrollBarAlwaysOff)return;
    const bool topologyChanged=!m_managed||m_metrics.cell!=metrics.cell||m_lastHeight!=height||m_groups.size()!=groups.size();
    m_applying=true;if(topologyChanged)resetWave();m_groups=groups;m_metrics=metrics;m_lastWidth=fullWidth;m_lastHeight=height;m_managed=true;
    QSet<QAbstractButton*> live;
    for(const auto &g:m_groups)for(auto b:g.buttons)if(b)live.insert(b);
    for(auto it=m_indicators.begin();it!=m_indicators.end();)
        if(!live.contains(it.key()))it=m_indicators.erase(it);else ++it;
    syncWeChatBadgeSource();
    QSet<QString> present;
    for(const auto &g:m_groups)present.insert(g.appId);
    for(auto it=m_reminders.begin();it!=m_reminders.end();){
        const bool hasTray=(it.key()=="wechat" && m_weChatTray) || (it.key()=="cn.lanxin" && m_lanxinTray.hasExporter());
        if(!present.contains(it.key()) && !hasTray)it=m_reminders.erase(it);
        else ++it;
    }
    ++m_batches;
    m_bar->setProperty("liquidDockManaged",true);m_bar->setProperty("liquidDockReservedWidth",0);
    // Native spacing must not add extra gaps around the reserved page host.
    m_container->layout()->setSpacing(0);
    // Let OEM retain its logical page-arrow visibility. Calling hide() after
    // its Show creates a LayoutRequest -> realign -> Show loop once native
    // square cells overflow but our smaller cells still fit. Proportional
    // sizing keeps one row, so native paging needs no footprint or input.
    m_pages->setFixedWidth(0);m_pages->setAttribute(Qt::WA_DontShowOnScreen,true);m_pages->setEnabled(false);
    m_bar->setFixedWidth(fullWidth);m_bar->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);m_bar->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // Preserve the native layout's item order and original buttons. GridLayout
    // is an exported public host API; no C++ private fields or object offsets.
    layout->setContentsMargins(metrics.padding,0,metrics.padding,0);
    const auto setSize=gridSize();
    setSize(layout,QSize(metrics.cell,height));
    for(const auto &g:groups) {
        auto *group=g.widget.data();if(!group)continue;
        group->setFixedSize(metrics.cell*g.buttons.size(),height);setSize(group->layout(),QSize(metrics.cell,height));
        for(auto b:g.buttons)if(b) {
            b->setFixedSize(metrics.cell,height);b->setIconSize(QSize(metrics.icon,metrics.icon));
            b->setProperty("liquidDockIconSize",metrics.icon);
            if(topologyChanged||!b->property("liquidDockScale").isValid()){b->setProperty("liquidDockScale",1.);b->setProperty("liquidDockLift",0.);}
            b->setProperty("doNotAnimate",true);b->setProperty("useIconHighlightEffect",false);
            b->setStyle(qApp->style());b->setMouseTracking(true);
            // QWidget can fill a themed urgent background before its paint event.
            // The translucent Dock uses its parent surface behind the artwork.
            b->setAttribute(Qt::WA_NoSystemBackground,true);
        }
        group->layout()->invalidate();group->layout()->activate();
    }
    m_content->setMinimumSize(metrics.content,height);m_content->setMaximumSize(QWIDGETSIZE_MAX,height);
    m_content->resize(qMax(metrics.content,m_bar->viewport()->width()),height);
    layout->invalidate();layout->activate();
    m_bar->horizontalScrollBar()->setRange(0,0);
    m_bar->horizontalScrollBar()->setPageStep(m_bar->viewport()->width());
    m_bar->horizontalScrollBar()->setValue(0);
    m_panel->setProperty("liquidDockIconSize",metrics.icon);m_panel->setProperty("liquidDockCount",count);
    m_panel->setProperty("liquidDockOverflow",metrics.overflow);m_panel->setProperty("liquidDockLayoutBatches",qulonglong(m_batches));
    m_applying=false;refreshTrayAttention();updatePointer(QCursor::pos());
}
void PanelDockCompat::restore() {
    hideBubbleNow();
    if(!m_managed)return;m_applying=true;resetWave();m_indicators.clear();m_managed=false;syncWeChatBadgeSource();
    if(auto *compat=m_panel->findChild<PanelLayoutCompat*>(QString(),Qt::FindDirectChildrenOnly))compat->setDockContentLength(0);
    for(auto it=m_saved.begin();it!=m_saved.end();++it){auto *w=it.key();w->setMinimumSize(it->minimum);w->setMaximumSize(it->maximum);
        w->setProperty("doNotAnimate",it->animation);w->setProperty("useIconHighlightEffect",it->highlight);
        if(w->property("liquidDockCollapsed").toBool()){w->setProperty("liquidDockCollapsed",QVariant());w->show();}
        if(auto *b=qobject_cast<QAbstractButton*>(w)){b->setProperty("liquidDockTrayAttention",QVariant());b->setProperty("liquidDockWindows",QVariant());b->setProperty("liquidDockIconSize",QVariant());b->setProperty("liquidDockScale",QVariant());b->setProperty("liquidDockLift",QVariant());b->setProperty("liquidDockPressFlash",QVariant());b->setIconSize(it->icon);if(it->style)b->setStyle(it->style);b->setAttribute(Qt::WA_NoSystemBackground,it->noSystemBackground);}}
    for(const auto &group:m_groups)if(group.widget){
        auto refresh=reinterpret_cast<void (*)(QWidget*)>(native(group.widget,"_ZN13UKUITaskGroup21refreshButtonsVisibleEv"));
        if(refresh)refresh(group.widget);
    }
    if(m_content){m_content->setMinimumSize(m_contentMinimum);m_content->setMaximumSize(m_contentMaximum);m_content->layout()->setContentsMargins(0,0,0,0);}
    if(m_pages){m_pages->setAttribute(Qt::WA_DontShowOnScreen,m_pagesOffscreen);m_pages->setEnabled(m_pagesEnabled);m_pages->setMinimumSize(m_pagesMinimum);m_pages->setMaximumSize(m_pagesMaximum);}
    if(m_container&&m_container->layout())m_container->layout()->setSpacing(m_containerSpacing);
    if(m_bar){m_bar->setHorizontalScrollBarPolicy(m_horizontalPolicy);m_bar->setVerticalScrollBarPolicy(m_verticalPolicy);m_bar->setProperty("liquidDockManaged",false);m_bar->setProperty("liquidDockReservedWidth",0);
        using Realign=void (*)(QWidget*);auto realign=reinterpret_cast<Realign>(native(m_bar,"_ZN11UKUITaskBar7realignEv"));if(realign)realign(m_bar);}
    m_lastWidth=-1;m_panel->setProperty("liquidDockIconSize",0);m_applying=false;
}
void PanelDockCompat::resetWave() {
    m_frame.stop();m_target=0;m_clicked.clear();m_pressed=false;m_hoverActive=false;
    for(const auto &g:m_groups)for(auto b:g.buttons)if(b){b->setProperty("liquidDockScale",1.);b->setProperty("liquidDockLift",0.);b->setProperty("liquidDockPressFlash",0.);b->update();}
    if(m_panel)m_panel->setProperty("liquidDockWaveRunning",false);
}
void PanelDockCompat::updatePointer(const QPoint &global,bool allowed) {
    const bool active=allowed&&m_managed&&m_bar&&m_panel->property("liquidDockHoverMagnification").toBool()
        &&m_bar->viewport()->rect().contains(m_bar->viewport()->mapFromGlobal(global));
    const bool changed=active!=m_hoverActive||(active&&global!=m_pointer);m_pointer=global;m_hoverActive=active;
    // Default-off hover never starts a frame timer or changes layout.
    if(changed){m_clock.restart();if(!m_frame.isActive())m_frame.start(0);}
}
void PanelDockCompat::feedback(QWidget *button,bool pressed) {
    if(!m_managed||!button||!m_panel->property("liquidDockClickFeedback").toBool())return;
    bool known=false;for(const auto &g:m_groups)for(auto b:g.buttons)known|=b==button;
    if(!known)return;
    m_clicked=button;m_pressed=pressed;m_feedbackClock.restart();m_clock.restart();
    if(pressed){button->setProperty("liquidDockPressFlash",1.);button->update();}
    if(!m_frame.isActive())m_frame.start(0);
}
void PanelDockCompat::frame() {
    if(!m_managed||!m_bar||!m_panel->isVisible()){resetWave();return;}
    const qreal dt=qMax(.001,m_clock.restart()/1000.);
    const qreal age=m_clicked?m_feedbackClock.elapsed()/1000.:1.;
    const qreal pulse=(!m_clicked||m_pressed||age>=.36)?0.:qSin(M_PI*age/.19)*qExp(-4.8*age);
    const qreal clickedX=m_clicked?m_clicked->mapTo(m_bar,m_clicked->rect().center()).x():-100000.;
    const qreal pointerX=m_bar->mapFromGlobal(m_pointer).x();
    bool moving=false;
    for(const auto &g:m_groups)for(auto b:g.buttons)if(b) {
        const bool clicked=b==m_clicked;
        const qreal distance=qAbs(b->mapTo(m_bar,b->rect().center()).x()-clickedX);
        const qreal weight=clicked?1.:distance<=m_metrics.cell*1.1?.20:0.;
        const qreal hover=m_hoverActive?.28*DockLayout::influence(b->mapTo(m_bar,b->rect().center()).x()-pointerX,m_metrics.cell*1.6):0.;
        qreal target=m_pressed?1.+hover-.10*weight:1.+hover+.18*pulse*weight;
        target=m_clicked?qBound(.86,target,1.24):qMin(1.35,target);
        const qreal current=b->property("liquidDockScale").isValid()?b->property("liquidDockScale").toDouble():1.;
        const qreal scale=DockLayout::advance(current,target,dt),lift=hover*4.2+(m_pressed?-.8*weight:1.4*pulse*weight);
        const qreal prevFlash=b->property("liquidDockPressFlash").toDouble();
        const qreal flash=clicked?(m_pressed?1.:qBound(0.,1.-age/.22,1.)):0.;
        // Holding mouse down keeps a static press highlight without spinning the 16ms timer.
        moving|=scale!=target||(!m_pressed&&flash>.01)||!qFuzzyCompare(1.+prevFlash,1.+flash);
        if(current!=scale||b->property("liquidDockLift").toDouble()!=lift||!qFuzzyCompare(1.+prevFlash,1.+flash)){
            b->setProperty("liquidDockScale",scale);b->setProperty("liquidDockLift",lift);b->setProperty("liquidDockPressFlash",flash);b->update();
        }
    }
    moving|=advanceIndicators(dt);
    ++m_frames;
    const bool running=moving||(m_clicked&&!m_pressed&&age<.36);
    m_panel->setProperty("liquidDockWaveFrames",qulonglong(m_frames));m_panel->setProperty("liquidDockWaveRunning",running);
    if(running)m_frame.start(16);else if(!m_pressed){if(!m_hoverActive)resetWave();else m_clicked.clear();}
}
bool PanelDockCompat::eventFilter(QObject *object,QEvent *event) {
    if(!m_panel)return false;
    if(object==qApp&&event->type()==QEvent::DynamicPropertyChange){
        const auto name=static_cast<QDynamicPropertyChangeEvent*>(event)->propertyName();
        if(name=="liquidDockTemperature"||name=="liquidDockBandwidth"||name=="liquidHideOemAssistant")schedule();
        return false;
    }
    if(object==m_panel&&event->type()==QEvent::DynamicPropertyChange){
        const auto name=static_cast<QDynamicPropertyChangeEvent*>(event)->propertyName();
        if(name=="liquidDockReducedMotion"){
            if(!m_reminders.isEmpty())advanceMessageReminder();
            if(!decorativeMotion()){
                for(auto it=m_indicators.begin();it!=m_indicators.end();++it){
                    it->width=it->targetWidth;it->mix=it->targetMix;
                    if(it.key())it.key()->update();
                }
            }
        }
        if(name=="liquidDockEnabled"||name=="liquidDockClickFeedback"||name=="liquidDockHoverMagnification"){resetWave();schedule();}
        if(name=="liquidDockHoverBubble"&&!m_panel->property("liquidDockHoverBubble").toBool())hideBubbleNow();
    }
    if(auto *win=qobject_cast<QWindow*>(object)){
        if(event->type()==QEvent::Show||event->type()==QEvent::Expose){
            const QByteArray cls=win->metaObject()->className();
            if(win->isVisible()&&(win->inherits("ThumbnailView")||cls.contains("Thumbnail")||cls.contains("Preview")))
                hideBubbleNow();
        }
        return false;
    }
    auto *w=qobject_cast<QWidget*>(object);if(!w)return false;
    if(event->type()==QEvent::Polish)watchTrayButton(w);
    const bool inBar=m_bar&&descendant(w,m_bar);
    if(m_managed && inBar && event->type()==QEvent::DynamicPropertyChange
        && static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName()=="urgent"
        && w->inherits("UKUITaskButton") && w->parentWidget()
        && w->parentWidget()->inherits("UKUITaskGroup") && w->property("urgent").toBool())
        startMessageReminder(appId(w->parentWidget()));
    if(m_managed&&inBar&&w->inherits("UKUITaskButton")&&(event->type()==QEvent::UpdateLater||event->type()==QEvent::EnabledChange||event->type()==QEvent::DynamicPropertyChange)){
        if(w->property("liquidDockCollapsed").toBool())for(const auto &group:m_groups)
            if(group.widget==w->parentWidget())for(auto leader:group.buttons)if(leader)leader->update();
    }
    if(m_managed&&inBar&&event->type()==QEvent::Paint&&w->property("liquidDockIconSize").toInt()>0){
        if(auto *button=qobject_cast<QToolButton*>(w)){
            QStyleOptionToolButton option;option.initFrom(button);option.icon=button->icon();option.iconSize=button->iconSize();option.toolButtonStyle=Qt::ToolButtonIconOnly;
            if(button->isDown())option.state|=QStyle::State_Sunken;
            if(button->isChecked())option.state|=QStyle::State_On;
            QPainter painter(button);
            // A QStyleSheetStyle wrapping the host style can paint a second plate
            // in CC_ToolButton. Share the icon renderer directly on managed cells.
            paintDockIcon(button,&option,&painter);
            const qreal pressFlash=button->property("liquidDockPressFlash").toDouble();
            if(pressFlash>.01){
                const int base=button->property("liquidDockIconSize").toInt();
                const qreal scale=qBound(.80,button->property("liquidDockScale").toDouble(),1.35);
                const bool magnify=m_panel->property("liquidDockHoverMagnification").toBool();
                const int inset=magnify?1:qMax(1,qRound(base*.12));
                const qreal size=qMax(1.,qMin(qreal(qMin(button->width()-inset,button->height()-(magnify?4:6))),base*scale));
                QPointF center=QRectF(button->rect()).center();
                center.ry()-=button->property("liquidDockLift").toDouble();
                if(button->isDown())center+=QPointF(button->style()->pixelMetric(QStyle::PM_ButtonShiftHorizontal),button->style()->pixelMetric(QStyle::PM_ButtonShiftVertical));
                const QRectF icon(center.x()-size/2,center.y()-size/2,size,size);
                const qreal radius=qBound(4.,size*.22,10.);
                QPainterPath clip;clip.addRoundedRect(icon,radius,radius);
                painter.save();painter.setRenderHint(QPainter::Antialiasing);painter.setClipPath(clip);painter.setPen(Qt::NoPen);
                QRadialGradient radial(icon.center()-QPointF(0,size*.28),size*.75);
                radial.setColorAt(0,QColor(255,255,255,int(58*pressFlash)));
                radial.setColorAt(.4,QColor(200,230,255,int(20*pressFlash)));
                radial.setColorAt(1,QColor(255,255,255,0));
                painter.setBrush(radial);painter.drawPath(clip);
                QLinearGradient sheen(icon.topLeft(),QPointF(icon.left(),icon.bottom()));
                sheen.setColorAt(0,QColor(255,255,255,int(34*pressFlash)));
                sheen.setColorAt(.42,QColor(255,255,255,int(8*pressFlash)));
                sheen.setColorAt(1,QColor(255,255,255,0));
                painter.setBrush(sheen);painter.drawPath(clip);
                painter.restore();
            }
            const int windows=button->property("liquidDockWindows").toInt();
            bool groupActive=false;
            if(windows>0){
                auto current=reinterpret_cast<WId (*)()>(native(button,"_ZN13KWindowSystem12activeWindowEv"));
                const WId active=current?current():0;
                // OEM isActiveWindow also compares the pinned launcher's ID 0
                // with activeWindow()==0. That lights every pinned group when
                // no real client has focus (for example, Show Desktop).
                QVector<qulonglong> ids;
                for(auto *member:button->parentWidget()->findChildren<QAbstractButton*>())
                    if(member->inherits("UKUITaskButton"))ids.append(taskButtonWindowId(member));
                groupActive=DockIndicator::state(ids,active).active;
            }
            button->setProperty("liquidDockGroupActive",groupActive);
            auto &anim=indicatorFor(button);
            const qreal targetWidth=indicatorTargetWidth(windows,groupActive),targetMix=groupActive?1.:0.;
            if(!decorativeMotion()){anim.width=targetWidth;anim.mix=targetMix;anim.targetWidth=targetWidth;anim.targetMix=targetMix;}
            else{
                const bool pending=qAbs(anim.width-targetWidth)>=.05||qAbs(anim.mix-targetMix)>=.05
                    ||qAbs(anim.targetWidth-targetWidth)>=.05||qAbs(anim.targetMix-targetMix)>=.05;
                anim.targetWidth=targetWidth;anim.targetMix=targetMix;
                if(pending&&!m_frame.isActive()){m_clock.restart();m_frame.start(0);}
            }
            if(anim.width>.05){
                painter.setRenderHint(QPainter::Antialiasing);painter.setPen(Qt::NoPen);
                // An idle app needs to read as a dot even on pale, transparent
                // wallpaper. Keep the active capsule distinct by length and hue.
                const bool light=LquiEffects::lightGlass();
                const QColor running=light?QColor(26,44,62):QColor(239,246,255);
                const QColor active=light?QColor(6,82,180):QColor(91,186,255);
                const qreal height=qMin(4.,anim.width);
                const QRectF mark((button->width()-anim.width)/2.,button->height()-3.5-height/2.,anim.width,height);
                if(anim.mix>.01){
                    QColor glow=active;glow.setAlpha(qRound(48*anim.mix));
                    painter.setBrush(glow);
                    painter.drawRoundedRect(mark.adjusted(-2.,-1.,2.,1.),3.,3.);
                }
                const qreal rim=qMin(.6,height*.15);
                painter.setBrush(light?QColor(255,255,255,135):QColor(6,16,28,145));
                painter.drawRoundedRect(mark.adjusted(-rim,-rim,rim,rim),height/2.+rim,height/2.+rim);
                painter.setBrush(mixRgb(running,active,anim.mix));
                painter.drawRoundedRect(mark,height/2.,height/2.);
            }
            return true;
        }
    }
    // This layout fits applications in a single row. Do not let OEM paging
    // move the content behind the hidden native arrows/scrollbars.
    if(m_managed&&inBar&&event->type()==QEvent::Wheel){event->accept();return true;}
    // OEM realign() rewrites GridLayout's preferred min/max cell sizes. A
    // zero-timer alone lets one expanded native frame reach the screen before
    // our compact cells return. Repair at layout/frame boundaries, before any
    // child painting; the unchanged fast path does not repaint or restart motion.
    if(m_managed&&!m_applying&&
       ((event->type()==QEvent::LayoutRequest&&inBar)||
        (event->type()==QEvent::UpdateRequest&&w==m_panel)||
        (event->type()==QEvent::Paint&&(w==m_panel||w->objectName()=="BackgroundWidget"))))apply();
    if(m_managed&&(inBar||w==m_panel)) {
        if(event->type()==QEvent::MouseMove)updatePointer(static_cast<QMouseEvent*>(event)->globalPos());
        else if(event->type()==QEvent::Enter||event->type()==QEvent::Leave)updatePointer(QCursor::pos());
        else if(event->type()==QEvent::MouseButtonPress&&static_cast<QMouseEvent*>(event)->button()==Qt::LeftButton)feedback(w,true);
        else if(event->type()==QEvent::MouseButtonRelease&&static_cast<QMouseEvent*>(event)->button()==Qt::LeftButton){feedback(w,false);schedule();}
        else if((event->type()==QEvent::UngrabMouse||event->type()==QEvent::WindowDeactivate)&&m_pressed){feedback(m_clicked?m_clicked.data():w,false);}
        else if(event->type()==QEvent::DragEnter){resetWave();}
        else if(event->type()==QEvent::Drop)schedule();
    }
    if(w==m_panel&&event->type()==QEvent::Hide){resetWave();hideBubbleNow();}
    if(!m_applying&&(w==m_panel||w==m_container||inBar||w->inherits("UKUITaskBar")))
        switch(event->type()){
        case QEvent::Show:case QEvent::Hide:case QEvent::Resize:case QEvent::LayoutRequest:case QEvent::ChildPolished:case QEvent::StyleChange:schedule();break;
        default:break;}
    const bool bubbleOn=m_managed&&m_panel->property("liquidDockHoverBubble").toBool()&&m_panel->width()>m_panel->height();
    if(bubbleOn){
        if(event->type()==QEvent::ToolTip&&(inBar||bubbleTarget(w,nullptr,nullptr)!=nullptr)){
            LiquidPopup::hideTextImmediate();
            event->accept();
            return true;
        }
        if(handleBubbleEvent(object,event))return true;
    }
    return false;
}
