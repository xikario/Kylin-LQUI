#include "PanelBehavior.h"
#include "TaskbarPinCompat.h"
#include "ControlCenterLauncher.h"
#include "TrayDragThreshold.h"
#include "LiquidPopup.h"
#include <QApplication>
#include <QAbstractButton>
#include <QToolButton>
#include <QLayout>
#include <QGridLayout>
#include <QBoxLayout>
#include <QScrollArea>
#include <QScreen>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QLibrary>
#include <QDebug>
#include <QDynamicPropertyChangeEvent>
#include <QElapsedTimer>
#include <QMenu>
#include <QCursor>
#include <QSettings>
#include <QStandardPaths>
#include <QDrag>
#include <QMimeData>
#include <QDropEvent>
#include <QPainter>
#include <QPixmapCache>
#include <QtMath>
#include <algorithm>
#include <functional>
#include <dlfcn.h>

namespace {
bool isSystemTrayRole(const QWidget *widget) {
    if(!widget)return false;
    const QString identity=widget->accessibleName();
    return identity.endsWith("_ukui-sidebar")
        || identity.endsWith("_kylin-nm")
        || identity.endsWith("_ukui-volume-control-applet-qt")
        || identity.endsWith("_ukui-power-manager-tray")
        || identity.endsWith("_ukui-bluetooth")
        || identity.endsWith("_ukui-search");
}

QPixmap readableOverflowIcon(QAbstractButton *button,int pixels,bool light) {
    const bool sysRole=isSystemTrayRole(button);
    const QString key=QStringLiteral("lqui-overflow-%1-%2-%3-%4-%5")
        .arg(button->icon().cacheKey()).arg(pixels).arg(button->isEnabled()).arg(int(light)).arg(int(sysRole));
    QPixmap cached;
    if(QPixmapCache::find(key,&cached))return cached;
    const QPixmap src=button->icon().pixmap(pixels,pixels,button->isEnabled()?QIcon::Normal:QIcon::Disabled);
    if(src.isNull())return src;
    QImage image=src.toImage().convertToFormat(QImage::Format_ARGB32);
    int visibleCount=0,chromaCount=0,maxAlpha=0,opaqueNeutralCount=0;
    int lumaHist[256]={};
    qreal neutralAlphaSum=0.0,neutralLumaSum=0.0;
    for(int y=0;y<image.height();++y){
        const auto *line=reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for(int x=0;x<image.width();++x){
            const QRgb c=line[x];
            const int a=qAlpha(c);
            if(a<20)continue;
            ++visibleCount;
            if(a>maxAlpha)maxAlpha=a;
            const int r=qRed(c),g=qGreen(c),b=qBlue(c);
            const int high=qMax(r,qMax(g,b)),low=qMin(r,qMin(g,b));
            if(high-low>=36){
                ++chromaCount;
            }else{
                const qreal luma=0.2126*r+0.7152*g+0.0722*b;
                neutralAlphaSum+=a;
                neutralLumaSum+=a*luma;
                if(a>=120){
                    ++lumaHist[qBound(0,qRound(luma),255)];
                    ++opaqueNeutralCount;
                }
            }
        }
    }
    if(visibleCount==0){
        QPixmapCache::insert(key,src);
        return src;
    }
    const bool monochrome=(chromaCount*100<=visibleCount*12);
    bool twoToneNeutral=false;
    if(opaqueNeutralCount>0){
        int minL=255,maxL=0;
        for(int i=0;i<256;++i){
            if(lumaHist[i]>0){
                if(i<minL)minL=i;
                if(i>maxL)maxL=i;
            }
        }
        if(maxL-minL>=85){
            const int mid=(minL+maxL)/2;
            int lowBand=0,highBand=0;
            for(int i=0;i<=mid-25;++i)lowBand+=lumaHist[i];
            for(int i=mid+25;i<256;++i)highBand+=lumaHist[i];
            twoToneNeutral=(lowBand*100>=opaqueNeutralCount*8
                            && highBand*100>=opaqueNeutralCount*8);
        }
    }
    if(twoToneNeutral || (!monochrome && !sysRole)){
        QPixmapCache::insert(key,src);
        return src;
    }
    const qreal avgLuma=neutralAlphaSum>0?(neutralLumaSum/neutralAlphaSum):0.0;
    const qreal alphaBoost=(monochrome && maxAlpha>0 && maxAlpha<165)?qMin(2.4,165.0/qreal(maxAlpha)):1.0;
    for(int y=0;y<image.height();++y){
        auto *line=reinterpret_cast<QRgb *>(image.scanLine(y));
        for(int x=0;x<image.width();++x){
            const QRgb c=line[x];
            const int a=qAlpha(c);
            if(a==0)continue;
            const int r=qRed(c),g=qGreen(c),b=qBlue(c);
            const int high=qMax(r,qMax(g,b)),low=qMin(r,qMin(g,b));
            if(high-low>=36)continue;
            if(light){
                const bool recolorAllNeutral=monochrome && avgLuma>120.0;
                if(recolorAllNeutral || (!monochrome && low>155))
                    line[x]=qRgba(20,34,48,qMin(255,qRound(a*alphaBoost)));
                else if(alphaBoost>1.0)
                    line[x]=qRgba(high>120?20:r,high>120?34:g,high>120?48:b,qMin(255,qRound(a*alphaBoost)));
            }else{
                const bool recolorAllNeutral=monochrome && avgLuma<145.0;
                if(recolorAllNeutral || (!monochrome && high<145))
                    line[x]=qRgba(232,240,249,qMin(255,qRound(a*alphaBoost)));
                else if(alphaBoost>1.0)
                    line[x]=qRgba(low<145?232:r,low<145?240:g,low<145?249:b,qMin(255,qRound(a*alphaBoost)));
            }
        }
    }
    QPixmap out=QPixmap::fromImage(image);
    out.setDevicePixelRatio(src.devicePixelRatio());
    QPixmapCache::insert(key,out);
    return out;
}
}

// GIO is already loaded by OEM QGSettings. Resolve its stable public C API so
// the style also loads on Qt hosts without GSettings development packages.
class PanelSettings {
public:
    PanelSettings(std::function<void()> changed):m_changed(std::move(changed)) {
        auto source=resolve<void *(*)()>("g_settings_schema_source_get_default");
        auto lookup=resolve<void *(*)(void *,const char *,int)>("g_settings_schema_source_lookup");
        auto has=resolve<int (*)(void *,const char *)>("g_settings_schema_has_key");
        auto release=resolve<void (*)(void *)>("g_settings_schema_unref");
        auto create=resolve<void *(*)(void *,void *,const char *)>("g_settings_new_full");
        m_get=resolve<int (*)(void *,const char *)>("g_settings_get_boolean");
        m_set=resolve<int (*)(void *,const char *,int)>("g_settings_set_boolean");
        m_unref=resolve<void (*)(void *)>("g_object_unref");
        auto connect=resolve<unsigned long (*)(void *,const char *,void (*)(),void *,void (*)(),int)>("g_signal_connect_data");
        if(!source || !lookup || !has || !release || !create || !m_get || !m_unref || !connect)return;
        void *schemas=source();if(!schemas)return;
        void *schema=lookup(schemas,"org.ukui.panel.settings",1);if(!schema)return;
        m_hasInline=has(schema,"statusnotifierbutton");
        if(has(schema,"showtaskview"))m_value=create(schema,nullptr,nullptr);
        release(schema);
        if(m_value) {
            connect(m_value,"changed::showtaskview",reinterpret_cast<void (*)()>(&PanelSettings::changed),this,nullptr,0);
            taskView(); // GSettings only notifies a key read after connection.
            if(m_hasInline) {
                connect(m_value,"changed::statusnotifierbutton",reinterpret_cast<void (*)()>(&PanelSettings::changed),this,nullptr,0);
                m_get(m_value,"statusnotifierbutton");
            }
        }
    }
    ~PanelSettings(){if(m_value)m_unref(m_value);}
    bool valid() const{return m_value;}
    bool taskView() const{return !m_value || m_get(m_value,"showtaskview");}
    void foldInlineTray(){if(m_value && m_hasInline && m_set && m_get(m_value,"statusnotifierbutton"))m_set(m_value,"statusnotifierbutton",0);}
private:
    template<class T>T resolve(const char *name){return reinterpret_cast<T>(m_gio.resolve(name));}
    static void changed(void *,char *,void *data){static_cast<PanelSettings *>(data)->m_changed();}
    QLibrary m_gio{QStringLiteral("libgio-2.0.so.0")};
    void *m_value=nullptr;
    int (*m_get)(void *,const char *)=nullptr;
    int (*m_set)(void *,const char *,int)=nullptr;
    bool m_hasInline=false;
    void (*m_unref)(void *)=nullptr;
    std::function<void()> m_changed;
};

// OEM hides a button whose SNI status is Passive; that hide is the app's
// request and must survive. Every other OEM setVisible(false) on hidden-group
// buttons only reflects the inline fold state, which the popup replaces.
static void *nativeSymbol(QWidget *widget,const char *name) {
    if(void *symbol=dlsym(RTLD_DEFAULT,name))return symbol;
    // Qt loads panel plugins with local symbol visibility. Resolve against
    // the already-loaded module owning this class, without loading another.
    Dl_info info{};
    if(!widget || !dladdr(widget->metaObject(),&info) || !info.dli_fname)return nullptr;
    void *module=dlopen(info.dli_fname,RTLD_LAZY|RTLD_NOLOAD);
    if(!module)return nullptr;
    void *symbol=dlsym(module,name);dlclose(module);return symbol;
}
static bool passive(QWidget *button) {
    using Status=int (*)(QWidget *);
    static const auto status=reinterpret_cast<Status>(nativeSymbol(button,"_ZN20StatusNotifierButton9getStatusEv"));
    return status && button->inherits("StatusNotifierButton") && status(button)==0;
}
static int actionArea(QWidget *button) {
    using Area=int (*)(QWidget *);
    static const auto area=reinterpret_cast<Area>(nativeSymbol(button,"_ZN20StatusNotifierButton13getActionAreaEv"));
    return area?area(button):0;
}

// On this OEM, every panel LayoutRequest emits realigned, and the status
// plugin unconditionally re-adds STORAGE buttons to its inline layout. Moving
// them back to our popup posts the next request. Route only that plugin's
// realigned connection through a geometry check; its direct item/settings
// updates and every other panel plugin keep their native paths.
class NativeTrayLayoutRouter final : public QObject {
    Q_OBJECT
public:
    using Realign=void (*)(QWidget *);
    static NativeTrayLayoutRouter *attach(QWidget *home,QObject *context) {
        QWidget *area=home;
        while(area && !area->inherits("StatusNotiferScrollArea"))area=area->parentWidget();
        QWidget *panel=home->window();
        QWidget *owner=area?area->parentWidget():nullptr;
        if(!owner || !owner->inherits("Plugin") || !panel->inherits("UKUIPanel")
            || panel->metaObject()->indexOfSignal("realigned()")<0)return nullptr;
        const auto realign=reinterpret_cast<Realign>(nativeSymbol(owner,"_ZN6Plugin7realignEv"));
        if(!realign)return nullptr;
        auto *router=new NativeTrayLayoutRouter(panel,owner,realign,context);
        const auto connection=connect(panel,SIGNAL(realigned()),router,SLOT(realign()));
        if(!connection || !disconnect(panel,SIGNAL(realigned()),owner,nullptr)) {
            delete router;return nullptr;
        }
        return router;
    }
private:
    NativeTrayLayoutRouter(QWidget *panel,QWidget *owner,Realign realign,QObject *context)
        :QObject(context),m_panel(panel),m_owner(owner),m_realign(realign),
         m_size(panel->size()),m_direction(panel->layoutDirection()),
         m_position(panel->property("position")),m_dpr(panel->devicePixelRatioF()) {}
private slots:
    void realign() {
        if(!m_panel || !m_owner || m_forwarding)return;
        const QSize size=m_panel->size();
        const auto direction=m_panel->layoutDirection();
        const QVariant position=m_panel->property("position");
        const qreal dpr=m_panel->devicePixelRatioF();
        if(size==m_size && direction==m_direction && position==m_position && qFuzzyCompare(dpr,m_dpr))return;
        // Record before forwarding: native layout can synchronously notify.
        m_size=size;m_direction=direction;m_position=position;m_dpr=dpr;
        QPointer<NativeTrayLayoutRouter> guard(this);
        m_forwarding=true;m_realign(m_owner);if(guard)m_forwarding=false;
    }
private:
    QPointer<QWidget> m_panel,m_owner;
    Realign m_realign;
    QSize m_size;
    Qt::LayoutDirection m_direction;
    QVariant m_position;
    qreal m_dpr;
    bool m_forwarding=false;
};

class TrayOverflow final : public QObject {
public:
    explicit TrayOverflow(QWidget *home):QObject(home),m_home(home) {
        m_popup=new LiquidPopup::Shell(home);m_popup->setObjectName("liquidTrayOverflow");
        m_popup->setWindowTitle("隐藏的托盘图标");
        m_scroll=new QScrollArea;m_scroll->setFrameShape(QFrame::NoFrame);
        m_scroll->setWidgetResizable(true);m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);m_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_scroll->setStyleSheet("QScrollArea,QScrollArea>QWidget>QWidget{background:transparent;border:0;}");
        m_content=new QWidget;m_grid=new QGridLayout(m_content);
        m_grid->setContentsMargins(0,0,0,0);m_grid->setSpacing(6);m_scroll->setWidget(m_content);
        m_popup->setContent(m_scroll);m_popup->hide();
        m_popup->installEventFilter(this);
        m_resync.setSingleShot(true);m_resync.setInterval(0);
        connect(&m_resync,&QTimer::timeout,this,&TrayOverflow::sync);
        m_openPending.setSingleShot(true);m_openPending.setInterval(tipSettleMs);
        connect(&m_openPending,&QTimer::timeout,this,[this]{open();});
        m_menuSettle.setSingleShot(true);m_menuSettle.setInterval(0);
        connect(&m_menuSettle,&QTimer::timeout,this,[this]{if(m_rootMenu && m_rootMenu->isVisible())anchorMenu(m_rootMenu);});
        QSettings settings(configFile(),QSettings::IniFormat);
        m_savedOrder=settings.value("tray/hiddenOrder").toStringList();
        m_maxColumns=qBound(3,settings.value("tray/maxColumns",3).toInt(),8);
        qApp->installEventFilter(this);
    }
    ~TrayOverflow() override{clearHoverTip();if(qApp)qApp->removeEventFilter(this);}
    void setMaxColumns(int value) {
        value=qBound(3,value,8);
        if(value==m_maxColumns)return;
        m_maxColumns=value;resync();
    }
    void sync() {
        if(m_syncing || !m_home || !m_home->layout())return;
        m_syncing=true;
        bool changed=false;
        auto *layout=m_home->layout();int arrowIndex=-1;
        for(int i=0;i<layout->count();++i) {
            auto *w=layout->itemAt(i)->widget();
            if(w && w->inherits("StatusNotifierStorageArrow")){m_arrow=qobject_cast<QToolButton *>(w);arrowIndex=i;break;}
        }
        if(!m_arrow){m_syncing=false;return;}
        if(!m_nativeLayout)m_nativeLayout=NativeTrayLayoutRouter::attach(m_home,this);
        // Native resetLayout and its animated moves can temporarily leave
        // STORAGE items after the already-existing arrow. Their action area
        // is authoritative; index order alone can bounce items between hosts.
        QList<QWidget *> hidden,shown;
        for(int i=0;i<layout->count();++i) {
            auto *w=layout->itemAt(i)->widget();
            if(w && w->inherits("StatusNotifierButton")) {
                const int area=actionArea(w);
                if(area==1 || (area==0 && i<arrowIndex))hidden.append(w);else shown.append(w);
            }
        }
        for(auto *w:shown) {
            const QVariant original=w->property("liquidTrayOriginalSizePolicy");
            if(original.isValid()){w->setSizePolicy(original.value<QSizePolicy>());w->setProperty("liquidTrayOriginalSizePolicy",QVariant());}
            for(int i=m_buttons.size()-1;i>=0;--i)if(m_buttons[i]==w){m_buttons.removeAt(i);changed=true;}
        }
        for(auto *w:hidden) {
            layout->removeWidget(w);
            if(!m_buttons.contains(w)) {
                m_buttons.append(w);
                connect(w,&QObject::destroyed,this,[this]{resync();});
            }
            w->setParent(m_content);
            sortId(w);
            changed=true;
        }
        if(!hidden.isEmpty()) {
            QList<QPointer<QWidget>> ordered;
            for(auto *w:hidden)ordered.append(w);
            for(const auto &w:m_buttons)if(w && !ordered.contains(w))ordered.append(w);
            m_buttons=ordered; // Follow OEM's persisted order after a drag/reset.
        }
        for(int i=m_buttons.size()-1;i>=0;--i)if(!m_buttons[i]){m_buttons.removeAt(i);changed=true;}
        if(!m_savedOrder.isEmpty())std::stable_sort(m_buttons.begin(),m_buttons.end(),[this](const auto &a,const auto &b){
            const int ai=m_savedOrder.indexOf(sortId(a)),bi=m_savedOrder.indexOf(sortId(b));
            return (ai<0?m_savedOrder.size():ai)<(bi<0?m_savedOrder.size():bi);
        });
        QList<QWidget *> active;
        for(const auto &w:m_buttons) {
            if(w->parentWidget()!=m_content)w->setParent(m_content);
            const bool inactive=passive(w);
            if(!w->property("liquidTrayOriginalSizePolicy").isValid())
                w->setProperty("liquidTrayOriginalSizePolicy",QVariant::fromValue(w->sizePolicy()));
            auto policy=w->sizePolicy();
            // OEM notification blinking uses QWidget::hide/show even while SNI
            // remains Active. Keep its cell during that interval so the entire
            // grid doesn't collapse and jump. Real Passive items still leave it.
            if(policy.retainSizeWhenHidden()!=!inactive){policy.setRetainSizeWhenHidden(!inactive);w->setSizePolicy(policy);}
            if(inactive)w->hide();else active.append(w);
        }
        // Preserve the compact default; the user can choose a wider upward grid.
        const int columns=qMin(m_maxColumns,qMax(1,active.size()));
        int cell=qMax(33,qMax(m_arrow->width(),m_arrow->height()));
        for(const auto &button:active)if(button)cell=qMax(cell,qMax(button->minimumSizeHint().width(),qMax(button->width(),button->height())));
        if(changed || cell!=m_cell || columns!=m_columns || active!=m_laidOut) {
            m_cell=cell;m_columns=columns;m_laidOut=active;
            while(auto *item=m_grid->takeAt(0))delete item;
            for(int i=0;i<active.size();++i)m_grid->addWidget(active[i],i/columns,i%columns);
            const int rows=qMax(1,(active.size()+columns-1)/columns);
            const int width=columns*cell+(columns-1)*6;
            const auto *screen=QGuiApplication::screenAt(m_arrow->mapToGlobal(m_arrow->rect().center()));
            const int maxHeight=screen?qMax(cell,screen->availableGeometry().height()/2):400;
            m_grid->activate();const QSize wanted=m_grid->minimumSize().expandedTo(QSize(width,rows*cell+(rows-1)*6));
            m_content->setMinimumSize(wanted);m_scroll->setFixedSize(wanted.width()+2,qMin(maxHeight,wanted.height()+2));
            // The popup's rows are independent of the OEM tray geometry.
            // Invalidating home here feeds its realign/animation back into us.
        }
        // OEM resetLayout/exchangeHideAndShow call setVisible(false) on these
        // buttons; inside the popup that left an empty glass bubble.
        for(auto *w:active)if(w->isHidden())w->show();
        // Keep the open bubble attached above the arrow: a removed row shrinks
        // it toward the arrow instead of leaving it floating at the old top.
        m_popup->reanchor(arrowRect(),m_scroll->size()+QSize(40,48));
        const bool open=m_popup->isVisible() && !m_popup->isClosing();
        syncArrow(open);
        if(active.isEmpty())m_arrow->setToolTip("暂无隐藏图标");
        m_home->setProperty("liquidTrayHiddenCount",active.size());
        if(active.isEmpty() || !m_home->isVisible()){cancelOpen();m_popup->hide();}
        m_syncing=false;
    }
    void toggle() {
        if(m_openPending.isActive()){cancelOpen();return;}
        if(m_popup->isVisible() && !m_popup->isClosing()){m_popup->dismiss();syncArrow(false);return;}
        sync();if(m_laidOut.isEmpty())return;
        // OEM CustomToolTip is anchored in enterEvent, so cancel that hover
        // through its normal leave handler before it can cover the popup.
        QEvent leave(QEvent::Leave);QApplication::sendEvent(m_arrow,&leave);
        LiquidPopup::hideText();
        // Drop tips at once and let the compositor repaint before sampling.
        if(dropNativeTips()) {
            syncArrow(true);
            m_openPending.start();
            return;
        }
        open();
    }
protected:
    bool eventFilter(QObject *object,QEvent *event) override {
        if(m_menuButton && !m_rootMenu && event->type()==QEvent::MouseButtonPress && object!=m_menuButton) {
            const auto *mouse=static_cast<QMouseEvent *>(event);
            // A right press ignored by the button propagates to its ancestors.
            // Only another input sequence invalidates the pending association.
            if(mouse->button()!=Qt::RightButton || mouse->globalPos()!=m_menuPressPosition || mouse->timestamp()!=m_menuPressTimestamp) {
                m_menuButton.clear();m_menuRequest.invalidate();
            }
        }
        if(m_openPending.isActive() && event->type()==QEvent::MouseButtonPress && object!=m_arrow)cancelOpen();
        if(m_openPending.isActive() && event->type()==QEvent::KeyPress
            && static_cast<QKeyEvent *>(event)->key()==Qt::Key_Escape)cancelOpen();
        if(m_pressed){
            const auto evType=event->type();
            if((object==m_pressed&&(evType==QEvent::Hide||evType==QEvent::UngrabMouse||(evType==QEvent::EnabledChange&&!m_pressed->isEnabled())))
                ||(object==m_pressed->window()&&(evType==QEvent::WindowDeactivate||evType==QEvent::Hide))){
                m_pressed.clear();m_suppressRelease=false;
            }
        }
        if(m_barPressed){
            const auto evType=event->type();
            if((object==m_barPressed&&(evType==QEvent::Hide||evType==QEvent::UngrabMouse||(evType==QEvent::EnabledChange&&!m_barPressed->isEnabled())))
                ||(object==m_barPressed->window()&&(evType==QEvent::WindowDeactivate||evType==QEvent::Hide))){
                m_barPressed.clear();m_barDragHandedOff=false;
            }
        }
        auto *button=qobject_cast<QWidget *>(object);
        if(button && button->inherits("StatusNotifierButton")) {
            if(event->type()==QEvent::Paint && m_buttons.contains(button)) {
                auto *abstract=qobject_cast<QAbstractButton *>(button);
                if(!abstract || abstract->icon().isNull())return false;
                QPainter painter(abstract);
                painter.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
                const bool light=m_popup?m_popup->lightSurface():false;
                if(abstract->isDown()){
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(light?QColor(20,38,58,34):QColor(155,195,230,44));
                    painter.drawRoundedRect(abstract->rect().adjusted(2,2,-2,-2),8,8);
                }else if(abstract->underMouse()){
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(light?QColor(20,38,58,18):QColor(255,255,255,24));
                    painter.drawRoundedRect(abstract->rect().adjusted(2,2,-2,-2),8,8);
                }
                const QSize raw=abstract->iconSize();
                const int base=(raw.isValid() && raw.width()>0 && raw.height()>0)?qMin(raw.width(),raw.height()):22;
                const int avail=qMax(16,qMin(abstract->width(),abstract->height())-8);
                const int size=qBound(16,base,avail);
                const QPixmap icon=readableOverflowIcon(abstract,qCeil(size*abstract->devicePixelRatioF()),light);
                painter.drawPixmap(QRect((abstract->width()-size)/2,(abstract->height()-size)/2,size,size),icon);
                if(abstract->hasFocus()){
                    painter.setPen(light?QColor(29,116,216,150):QColor(160,215,245,140));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawRoundedRect(abstract->rect().adjusted(2,2,-2,-2),7,7);
                }
                return true;
            }
            if(event->type()==QEvent::Enter && m_popup->isVisible() && !m_popup->isClosing() && m_buttons.contains(button)) {
                if(m_hoverButton!=button)clearHoverTip();
                m_hoverButton=button;
            } else if(m_hoverButton==button && (event->type()==QEvent::Leave || event->type()==QEvent::Hide || event->type()==QEvent::MouseButtonPress))clearHoverTip();
            if(event->type()==QEvent::MouseButtonPress || event->type()==QEvent::MouseButtonDblClick) {
                auto *mouse=static_cast<QMouseEvent *>(event);
                if(event->type()==QEvent::MouseButtonPress) {
                    m_pressed.clear();m_suppressRelease=false;
                    if(mouse->button()==Qt::RightButton && (m_buttons.contains(button) || button->parentWidget()==m_home)) {
                        m_menuButton=button;m_menuAnchor=QRect(button->mapToGlobal(QPoint()),button->size());
                        m_menuPressPosition=mouse->globalPos();m_menuPressTimestamp=mouse->timestamp();
                        m_menuRequest.start();m_rootMenu.clear();
                    }
                }
                if(mouse->button()==Qt::LeftButton && m_buttons.contains(button)) {
                    m_pressed=button;m_pressPosition=mouse->pos();
                    m_pressGlobal=TrayDrag::globalMousePoint(button,mouse);
                    m_suppressRelease=false;
                } else if(mouse->button()==Qt::LeftButton && isOwnBarButton(button)) {
                    m_barPressed=button;
                    m_barPressGlobal=TrayDrag::globalMousePoint(button,mouse);
                    m_barDragHandedOff=false;
                }
            } else if(event->type()==QEvent::MouseMove && m_pressed==button) {
                auto *mouse=static_cast<QMouseEvent *>(event);
                if(mouse->buttons()&Qt::LeftButton) {
                    if(TrayDrag::exceeds(m_pressGlobal,TrayDrag::globalMousePoint(button,mouse),button->size())) {
                        startDrag(button);return true;
                    }
                    // Consume sub-threshold moves inside the popup so system
                    // icons never leak MouseMove into OEM's stale drag origin.
                    event->accept();return true;
                }
                m_pressed.clear();
            } else if(event->type()==QEvent::MouseMove && m_barPressed==button) {
                auto *mouse=static_cast<QMouseEvent *>(event);
                if(mouse->buttons()&Qt::LeftButton) {
                    if(!m_barDragHandedOff) {
                        if(!TrayDrag::exceeds(m_barPressGlobal,TrayDrag::globalMousePoint(button,mouse),button->size())) {
                            event->accept();return true;
                        }
                        m_barDragHandedOff=true;
                    }
                } else {
                    m_barPressed.clear();m_barDragHandedOff=false;
                }
            } else if(event->type()==QEvent::MouseButtonRelease
                && static_cast<QMouseEvent *>(event)->button()==Qt::LeftButton) {
                if(m_pressed==button) {
                    m_pressed.clear();
                    if(m_suppressRelease) {
                        m_suppressRelease=false;
                        if(auto *ab=qobject_cast<QAbstractButton *>(button))ab->setDown(false);
                        return true;
                    }
                } else if(m_barPressed==button) {
                    m_barPressed.clear();m_barDragHandedOff=false;
                }
            }
            if(event->type()==QEvent::DragEnter || event->type()==QEvent::DragMove || event->type()==QEvent::Drop) {
                auto *drop=static_cast<QDropEvent *>(event);
                auto *source=qobject_cast<QWidget *>(drop->source());
                if(!source)source=m_dragSource;
                if(source && source->inherits("StatusNotifierButton") && source!=button
                    && (m_buttons.contains(source) || m_buttons.contains(button))
                    && (m_buttons.contains(button) || button->parentWidget()==m_home)) {
                    drop->setDropAction(Qt::MoveAction);drop->accept();
                    if(event->type()==QEvent::Drop) {
                        if(m_buttons.contains(source) && m_buttons.contains(button))reorder(source,button);
                        else migrate(source,button);
                    }
                    return true;
                }
            }
        }
        if(auto *menu=qobject_cast<QMenu *>(object)) {
            if(event->type()==QEvent::Show && m_menuButton && m_menuRequest.isValid() && m_menuRequest.elapsed()<2000 && !m_rootMenu) {
                bool submenu=false;
                for(auto *w:QApplication::topLevelWidgets())if(auto *parent=qobject_cast<QMenu *>(w))
                    if(parent!=menu && parent->isVisible())for(auto *action:parent->actions())if(action->menu()==menu)submenu=true;
                if(!submenu)m_rootMenu=menu;
            }
            if(menu==m_rootMenu && event->type()==QEvent::Show)anchorMenu(menu);
            // An app rebuilding its open dbusmenu makes OEM clear/refill it one
            // action at a time and popup() it again at the cursor. Re-attach
            // once after that burst, not on every intermediate size.
            if(menu==m_rootMenu && (event->type()==QEvent::Resize || event->type()==QEvent::Move))m_menuSettle.start();
            if(menu==m_rootMenu && event->type()==QEvent::Hide) {
                m_menuSettle.stop();m_rootMenu.clear();m_menuButton.clear();m_menuRequest.invalidate();
            }
        }
        if(object==m_popup) {
            if(event->type()==QEvent::Hide && m_arrow){clearHoverTip();cancelOpen();m_lastHide.start();syncArrow(false);}
            // A click on the arrow while open collapses with motion. Other
            // outside clicks keep Qt's instant close and replay to the target.
            if(event->type()==QEvent::MouseButtonPress && m_arrow) {
                auto *mouse=static_cast<QMouseEvent *>(event);
                if(mouse->button()==Qt::LeftButton && arrowRect().contains(mouse->globalPos())){toggle();return true;}
            }
        }
        if(object==m_arrow) {
            if(event->type()==QEvent::DragEnter || event->type()==QEvent::DragMove || event->type()==QEvent::Drop) {
                auto *drop=static_cast<QDropEvent *>(event);auto *source=qobject_cast<QWidget *>(drop->source());
                if(!source)source=m_dragSource;
                if(source && source->inherits("StatusNotifierButton")
                    && (m_buttons.contains(source) || source->parentWidget()==m_home)) {
                    drop->setDropAction(Qt::MoveAction);drop->accept();
                    if(event->type()==QEvent::Drop && !m_buttons.contains(source))migrate(source,nullptr);
                    return true;
                }
            }
            // Filters run before OEM enterEvent shows its tooltip, so this is
            // the last moment the area above the arrow is clean to sample.
            if(event->type()==QEvent::Enter && !m_popup->isVisible() && !m_laidOut.isEmpty())
                m_popup->prime(arrowRect(),LiquidPopup::Placement::Above);
            if(event->type()==QEvent::Leave && m_pendingFromMouse && m_openPending.isActive())cancelOpen();
            if(event->type()==QEvent::MouseButtonPress && static_cast<QMouseEvent *>(event)->button()==Qt::LeftButton) {
                if(m_lastHide.isValid() && m_lastHide.elapsed()<180)return true;
                m_pendingFromMouse=true;
                toggle();return true;
            }
            if(event->type()==QEvent::MouseButtonRelease && static_cast<QMouseEvent *>(event)->button()==Qt::LeftButton)return true;
            // OEM mouseMoveEvent always starts a modal QDrag on the arrow.
            if(event->type()==QEvent::MouseMove)return true;
            if(event->type()==QEvent::KeyPress) {
                const int key=static_cast<QKeyEvent *>(event)->key();
                if(key==Qt::Key_Space || key==Qt::Key_Return || key==Qt::Key_Up){m_pendingFromMouse=false;toggle();return true;}
            }
            if(event->type()==QEvent::Move)resync();
        }
        // Suppress only the arrow's stale tip. Icons inside the popup retain
        // their native application tooltip, positioned beside the real icon.
        if(event->type()==QEvent::Show && object->inherits("CustomToolTip")
            && m_popup->isVisible() && !m_popup->isClosing()) {
            QPointer<QWidget> tip=qobject_cast<QWidget *>(object),owner=m_hoverButton;
            QTimer::singleShot(0,this,[this,tip,owner]{
                if(!tip)return;
                if(!owner || owner!=m_hoverButton || !owner->isVisible() || !m_popup->isVisible() || m_popup->isClosing()
                    || !QRect(owner->mapToGlobal(QPoint()),owner->size()).contains(QCursor::pos())){tip->hide();return;}
                m_hoverTip=tip;
                const QRect anchor(owner->mapToGlobal(QPoint()),owner->size());
                auto *screen=QGuiApplication::screenAt(anchor.center());if(!screen)return;
                const auto area=screen->availableGeometry();
                const int x=qBound(area.left(),anchor.center().x()-tip->width()/2,qMax(area.left(),area.right()-tip->width()+1));
                int y=anchor.top()-tip->height()-6;if(y<area.top())y=anchor.bottom()+6;
                y=qBound(area.top(),y,qMax(area.top(),area.bottom()-tip->height()+1));tip->move(x,y);
            });
        }
        if(event->type()==QEvent::Hide && object->isWidgetType() && static_cast<QWidget *>(object)->isHidden()
            && static_cast<QWidget *>(object)->parentWidget()==m_content)resync();
        if(m_home && (object==m_home || object==m_home->window())) {
            if(event->type()==QEvent::Hide){cancelOpen();m_popup->hide();}
            // The tray shifts whenever neighbours resize; follow it instead
            // of closing the popup under the pointer.
            else if(event->type()==QEvent::Move || event->type()==QEvent::Resize)resync();
        }
        return false;
    }
private:
    static constexpr int tipSettleMs=50;
    static QString configFile(){return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)+"/ukui/liquid-panel.ini";}
    static const char *dragMime(){return "application/x-ukui-liquid-tray-button";}
    bool isOwnBarButton(QWidget *button) const {
        if(!m_home || !button || m_buttons.contains(button))return false;
        QWidget *panelWin=m_home->window();
        if(!panelWin || button->window()!=panelWin || !panelWin->inherits("UKUIPanel"))return false;
        if(LquiControl::enabled() && (!button->property("liquidSystemPage").toString().isEmpty() || !TrayDrag::systemRole(button).isEmpty()))return false;
        return true;
    }
    void clearHoverTip(){if(m_hoverTip)m_hoverTip->hide();m_hoverTip.clear();m_hoverButton.clear();}
    void cancelOpen(){m_openPending.stop();syncArrow(false);}
    void open(){
        if(!m_home || !m_home->isVisible() || !m_arrow || !m_arrow->isVisible() || m_laidOut.isEmpty()) {cancelOpen();return;}
        m_popup->openAt(arrowRect(),LiquidPopup::Placement::Above);syncArrow(true);
    }
    QString sortId(QWidget *button) {
        if(!button)return {};
        if(button->property("liquidTraySortIdRead").toBool())return button->property("liquidTraySortId").toString();
        // This OEM getter performs an asynchronous Id refresh. Call once after
        // the ready button enters its layout, never on every repaint or sync.
        using Id=QString (*)(QWidget *);
        static const auto id=reinterpret_cast<Id>(nativeSymbol(button,"_ZN20StatusNotifierButton28hideAbleStatusNotifierButtonEv"));
        QString value=button->property("liquidTraySortId").toString();
        if(value.isEmpty() && id)value=id(button);
        button->setProperty("liquidTraySortId",value);button->setProperty("liquidTraySortIdRead",true);
        if(value.isEmpty() && id && !button->property("liquidTraySortIdRetried").toBool()) {
            button->setProperty("liquidTraySortIdRetried",true);QPointer<QWidget> guard(button);
            QTimer::singleShot(250,this,[this,guard]{
                if(!guard)return;guard->setProperty("liquidTraySortIdRead",false);sortId(guard);resync();
            });
        }
        return value;
    }
    void reorder(QWidget *source,QWidget *target) {
        const int from=m_buttons.indexOf(source),to=m_buttons.indexOf(target);
        if(from<0 || to<0 || from==to)return;
        m_buttons.move(from,to);
        QStringList order;
        for(const auto &w:m_buttons){const QString id=sortId(w);if(!id.isEmpty() && !order.contains(id))order.append(id);}
        for(const auto &id:m_savedOrder)if(!order.contains(id))order.append(id);
        m_savedOrder=order;QSettings settings(configFile(),QSettings::IniFormat);settings.setValue("tray/hiddenOrder",order);
        sync();
    }
    void startDrag(QWidget *button) {
        if(m_dragSource)return;
        clearHoverTip();
        QPointer<TrayOverflow> guard(this);m_dragSource=button;m_suppressRelease=true;
        QPointer<QDrag> drag=new QDrag(button);auto *mime=new QMimeData;mime->setData(dragMime(),QByteArray("move"));drag->setMimeData(mime);
        if(auto *tool=qobject_cast<QAbstractButton *>(button)) {
            drag->setPixmap(readableOverflowIcon(tool,32,m_popup?m_popup->lightSurface():false));tool->setDown(false);
        }
        drag->exec(Qt::MoveAction);if(drag)drag->deleteLater();
        if(guard)m_dragSource.clear();
    }
    void migrate(QWidget *source,QWidget *target) {
        QWidget *owner=m_home;
        while(owner && !owner->inherits("StatusNotiferScrollArea"))owner=owner->parentWidget();
        const QString from=sortId(source),to=sortId(target);
        using Save=void (*)(QWidget *,QString,QString);using Reset=void (*)(QWidget *);
        static const auto save=reinterpret_cast<Save>(nativeSymbol(owner,"_ZN23StatusNotiferScrollArea12saveSettingsE7QStringS0_"));
        static const auto reset=reinterpret_cast<Reset>(nativeSymbol(owner,"_ZN23StatusNotiferScrollArea11resetLayoutEv"));
        if(!owner || !save || from.isEmpty() || (target && to.isEmpty()) || (!target && !reset))return;
        // Let the native settings owner update its own maps; never feed -1
        // layout indexes to its animation/switchButtons path.
        save(owner,from,to);if(!target)reset(owner);resync();
    }
    void anchorMenu(QMenu *menu) {
        const auto *screen=QGuiApplication::screenAt(m_menuAnchor.center());
        if(!screen || !menu->width() || !menu->height())return;
        const QRect available=screen->availableGeometry();
        const int x=qBound(available.left(),m_menuAnchor.center().x()-menu->width()/2,qMax(available.left(),available.right()-menu->width()+1));
        const int y=qMax(available.top(),m_menuAnchor.top()-8-menu->height());
        if(menu->pos()!=QPoint(x,y))menu->move(x,y);
    }
    // Both OEM CustomToolTip and the liquid tooltip fade out over several
    // frames; any tip still mapped is captured into the glass as ghost text.
    bool dropNativeTips() const {
        bool dropped=false;
        for(auto *w:QApplication::topLevelWidgets()) {
            if(w==m_popup || !w->isVisible())continue;
            if(w->inherits("CustomToolTip") || w->windowType()==Qt::ToolTip){w->hide();dropped=true;}
        }
        return dropped;
    }
    QRect arrowRect() const{return m_arrow?QRect(m_arrow->mapToGlobal(QPoint()),m_arrow->size()):QRect();}
    void syncArrow(bool open) {
        if(!m_arrow)return;
        if(m_upIcon.isNull())m_upIcon=QIcon::fromTheme("ukui-up-symbolic");
        if(m_downIcon.isNull())m_downIcon=QIcon::fromTheme("ukui-down-symbolic");
        const QIcon &icon=open?m_downIcon:m_upIcon;
        // setIcon() invalidates the native layout even if visually identical.
        // Reuse the icon and avoid a LayoutRequest -> sync -> setIcon loop.
        if(m_arrow->icon().cacheKey()!=icon.cacheKey())m_arrow->setIcon(icon);
        const QString tooltip=open?"收起隐藏图标":"向上展开隐藏图标";
        if(m_arrow->toolTip()!=tooltip)m_arrow->setToolTip(tooltip);
    }
    // Coalesced: OEM emits several hides/moves per layout reset.
    void resync(){if(!m_resync.isActive())m_resync.start();}
private:
    QPointer<QWidget> m_home;
    NativeTrayLayoutRouter *m_nativeLayout=nullptr;
    QPointer<QToolButton> m_arrow;
    LiquidPopup::Shell *m_popup;
    QScrollArea *m_scroll;
    QWidget *m_content;
    QGridLayout *m_grid;
    QList<QPointer<QWidget>> m_buttons;
    bool m_syncing=false;
    int m_cell=-1,m_columns=-1,m_maxColumns=3;
    QList<QWidget *> m_laidOut;
    QElapsedTimer m_lastHide;
    QTimer m_resync;
    QTimer m_openPending;
    QTimer m_menuSettle;
    QStringList m_savedOrder;
    QPointer<QWidget> m_pressed,m_barPressed,m_dragSource,m_menuButton;
    QPointer<QWidget> m_hoverButton,m_hoverTip;
    QPoint m_pressPosition;
    QPointF m_pressGlobal,m_barPressGlobal;
    bool m_suppressRelease=false;
    bool m_barDragHandedOff=false;
    bool m_pendingFromMouse=false;
    QPointer<QMenu> m_rootMenu;
    QRect m_menuAnchor;
    QPoint m_menuPressPosition;
    ulong m_menuPressTimestamp=0;
    QElapsedTimer m_menuRequest;
    QIcon m_upIcon,m_downIcon;
};

PanelBehavior::PanelBehavior(QObject *parent):QObject(parent) {
    new TaskbarPinCompat(this);
    m_pending.setSingleShot(true);m_pending.setInterval(0);
    connect(&m_pending,&QTimer::timeout,this,&PanelBehavior::reconcile);
    m_settings=std::make_unique<PanelSettings>([this]{schedule();});
    qApp->installEventFilter(this);schedule();
}
PanelBehavior::~PanelBehavior(){if(qApp)qApp->removeEventFilter(this);}
void PanelBehavior::schedule(){if(!m_syncing && !m_pending.isActive())m_pending.start();}
void PanelBehavior::reconcile() {
    m_syncing=true;
    // This key is the OEM inline expansion state, not icon classification.
    // A stale true state (also set by native drag-enter) fights the independent
    // upward popup during icon/app removal and can resize the whole taskbar.
    for(auto *w:QApplication::allWidgets()) {
        if(w->inherits("TaskViewButton") && m_settings->valid()) {
            const bool show=m_settings->taskView();
            w->setVisible(show);
            if(auto *parent=w->parentWidget())
                if(auto *divider=parent->findChild<QWidget *>("Divider",Qt::FindDirectChildrenOnly))divider->setVisible(show);
        }
        if(w->objectName()=="StatusNotifier_statusNotifierWidget" && !w->property("liquidTrayAttached").toBool()) {
            w->setProperty("liquidTrayAttached",true);auto *tray=new TrayOverflow(w);m_trays.insert(tray);
            connect(tray,&QObject::destroyed,this,[this,tray]{m_trays.remove(tray);});
        }
    }
    if(!m_trays.isEmpty())m_settings->foldInlineTray();
    for(auto *tray:m_trays)tray->sync();
    m_syncing=false;
}
bool PanelBehavior::eventFilter(QObject *object,QEvent *event) {
    if(object==qApp && event->type()==QEvent::DynamicPropertyChange
        && static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName()=="liquidTrayMaxColumns") {
        for(auto *tray:m_trays)tray->setMaxColumns(qApp->property("liquidTrayMaxColumns").toInt());
        return false;
    }
    auto *w=qobject_cast<QWidget *>(object);if(!w)return false;
    switch(event->type()) {
    case QEvent::Show:
        if(w->inherits("TaskViewButton") && m_settings->valid() && !m_settings->taskView())w->hide();
        Q_FALLTHROUGH();
    case QEvent::Polish:case QEvent::ChildPolished:case QEvent::ParentChange:case QEvent::LayoutRequest:
        if(w->inherits("TaskViewButton") || w->inherits("StatusNotifierButton")
            || w->inherits("StatusNotifierStorageArrow") || w->objectName()=="StatusNotifier_statusNotifierWidget"
            || w->inherits("UKUIStartBarWidget"))schedule();
        break;
    default:break;
    }
    return false;
}

#include "PanelBehavior.moc"
