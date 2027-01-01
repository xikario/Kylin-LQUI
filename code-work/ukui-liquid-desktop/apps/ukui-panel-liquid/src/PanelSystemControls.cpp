#include "PanelSystemControls.h"
#include "ControlCenterLauncher.h"
#include "TrayDragThreshold.h"
#include "../../../shared/effects/EffectsPolicy.h"
#include <QAbstractButton>
#include <QDynamicPropertyChangeEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmapCache>
#include <QtMath>
#include <QWidget>
#include <QWindow>
#include <dlfcn.h>
namespace {
using GridSize=QSize (*)(QLayout*);
using GridWidth=void (*)(QLayout*,int);
GridSize gridMinimum(){return reinterpret_cast<GridSize>(dlsym(RTLD_DEFAULT,"_ZNK4UKUi10GridLayout15cellMinimumSizeEv"));}
GridSize gridMaximum(){return reinterpret_cast<GridSize>(dlsym(RTLD_DEFAULT,"_ZNK4UKUi10GridLayout15cellMaximumSizeEv"));}
GridWidth gridFixed(){return reinterpret_cast<GridWidth>(dlsym(RTLD_DEFAULT,"_ZN4UKUi10GridLayout17setCellFixedWidthEi"));}
void restoreGrid(QLayout *layout,int low,int high){
    auto minimum=reinterpret_cast<GridWidth>(dlsym(RTLD_DEFAULT,"_ZN4UKUi10GridLayout19setCellMinimumWidthEi"));
    auto maximum=reinterpret_cast<GridWidth>(dlsym(RTLD_DEFAULT,"_ZN4UKUi10GridLayout19setCellMaximumWidthEi"));
    if(minimum&&maximum){minimum(layout,low);maximum(layout,high);}
}

QPixmap readableIcon(QAbstractButton *button,int pixels){
    const bool light=LquiEffects::lightGlass();
    const QString key=QString("lqui-system-%1-%2-%3-%4").arg(button->icon().cacheKey()).arg(pixels).arg(button->isEnabled()).arg(int(light));QPixmap pixmap;
    if(QPixmapCache::find(key,&pixmap))return pixmap;
    QImage image=button->icon().pixmap(pixels,pixels,button->isEnabled()?QIcon::Normal:QIcon::Disabled).toImage().convertToFormat(QImage::Format_ARGB32);
    // Symbolic icons may arrive black from a light UKUI icon theme. Brighten
    // only dark neutral pixels; retain battery and notification status colors.
    // Light glass rewrites bright neutral glyphs to dark ink; colored pixels stay.
    for(int y=0;y<image.height();++y){auto *line=reinterpret_cast<QRgb*>(image.scanLine(y));for(int x=0;x<image.width();++x){const QRgb color=line[x];const int high=qMax(qRed(color),qMax(qGreen(color),qBlue(color))),low=qMin(qRed(color),qMin(qGreen(color),qBlue(color)));if(!qAlpha(color)||high-low>=45)continue;if(light){if(low>170)line[x]=qRgba(20,34,48,qAlpha(color));}else if(high<145)line[x]=qRgba(217,228,239,qAlpha(color));}}
    pixmap=QPixmap::fromImage(image);QPixmapCache::insert(key,pixmap);return pixmap;
}
QString role(QWidget *widget){
    return TrayDrag::systemRole(widget);
}
class Capsule:public QWidget {
public:Capsule(QWidget *parent):QWidget(parent){setObjectName("liquidSystemCapsule");setAttribute(Qt::WA_TransparentForMouseEvents);setAttribute(Qt::WA_TranslucentBackground);}
protected:void paintEvent(QPaintEvent*)override{
    const bool light=LquiEffects::lightGlass();
    QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(light?QColor(20,38,58,38):QColor(100,116,139,150),1));
    p.setBrush(light?QColor(255,255,255,165):QColor(10,16,23,135));
    p.drawRoundedRect(QRectF(rect()).adjusted(.5,.5,-.5,-.5),11,11);
    const int separator=property("separatorX").toInt();
    if(separator>0){p.setPen(light?QColor(20,38,58,36):QColor("#334155"));p.drawLine(separator,(height()-20)/2,separator,(height()+20)/2);}
}
};
}
PanelSystemControls::PanelSystemControls(QObject *parent):QObject(parent){setObjectName("liquidSystemControls");pending.setSingleShot(true);connect(&pending,&QTimer::timeout,this,&PanelSystemControls::sync);qApp->installEventFilter(this);schedule();}
PanelSystemControls::~PanelSystemControls(){if(qApp)qApp->removeEventFilter(this);restore();}
void PanelSystemControls::schedule(){if(!applying&&!pending.isActive())pending.start(0);}
void PanelSystemControls::clearPressed(bool resetDown){
    if(pressedButton&&resetDown)pressedButton->setDown(false);
    pressedButton.clear();
    pressCancelled=false;
}
void PanelSystemControls::restore(){
    ++activationRevision;
    clearPressed(true);
    applying=true;if(capsule)delete capsule;
    if(cluster){cluster->setProperty("liquidUnifiedStatus",false);cluster->update();cluster.clear();}
    for(const auto &saved:originals)if(saved.widget){saved.widget->setMinimumSize(saved.minimum);saved.widget->setMaximumSize(saved.maximum);saved.widget->setIconSize(saved.icon);saved.widget->setProperty("liquidSystemPage",QVariant());}
    for(const auto &saved:hosts)if(saved.widget&&saved.widget->layout())restoreGrid(saved.widget->layout(),saved.minimum,saved.maximum);
    for(const auto &saved:bounds)if(saved.widget){saved.widget->setMinimumSize(saved.minimum);saved.widget->setMaximumSize(saved.maximum);saved.widget->updateGeometry();}
    bounds.clear();hosts.clear();originals.clear();capsule.clear();
    // The set of icons can grow after the initial geometry was recorded.
    // Let the OEM rebuild its present-day extents when opting out.
    QWidget *area=home?home->parentWidget():nullptr;while(area&&!area->inherits("StatusNotiferScrollArea"))area=area->parentWidget();
    if(area){Dl_info info{};if(dladdr(area->metaObject(),&info)&&info.dli_fname){void *module=dlopen(info.dli_fname,RTLD_LAZY|RTLD_NOLOAD);if(module){using Realign=void (*)(QWidget*);auto realign=reinterpret_cast<Realign>(dlsym(module,"_ZN23StatusNotiferScrollArea7realignEv"));if(realign)realign(area);dlclose(module);}}}
    applying=false;
}
void PanelSystemControls::sync(){
    if(applying)return;
    if(!LquiControl::enabled()){if(!originals.isEmpty()||capsule)restore();return;}
    if(!home)for(auto *w:QApplication::allWidgets())if(w->objectName()=="StatusNotifier_outwidget"&&w->window()->inherits("UKUIPanel")){home=w;break;}
    if(!home)return;
    if(home->window()->width()<home->window()->height()){restore();return;}
    applying=true;
    qApp->setProperty("lquiControlSyncs",qApp->property("lquiControlSyncs").toInt()+1);
    for(auto it=originals.begin();it!=originals.end();){
        const auto saved=it.value();
        if(!saved.widget){it=originals.erase(it);continue;}
        if(saved.widget->window()!=home->window()){
            saved.widget->setMinimumSize(saved.minimum);saved.widget->setMaximumSize(saved.maximum);saved.widget->setIconSize(saved.icon);saved.widget->setProperty("liquidSystemPage",QVariant());it=originals.erase(it);
        }else ++it;
    }
    // Keep OEM parents, ordering and icon updates intact. Only the three core
    // button extents and their primary action change; wheel/context stay native.
    for(auto *button:home->findChildren<QAbstractButton*>())if((button->inherits("StatusNotifierButton")||button->inherits("StatusNotifierStorageArrow"))&&button->window()==home->window()){
        const auto page=role(button);
        if(!originals.contains(button))originals.insert(button,{button,button->minimumSize(),button->maximumSize(),button->iconSize()});
        if(button->property("liquidSystemPage").toString()!=page)button->setProperty("liquidSystemPage",page);
        if(button->minimumWidth()!=25||button->maximumWidth()!=25)button->setFixedWidth(25);

    }
    // Use the OEM layout's public cell constraint instead of fighting its
    // square size hint or replacing/reparenting native tray items.
    int total=0;
    auto widthFor=[this](QWidget *widget,int width){if(!bounds.contains(widget))bounds.insert(widget,{widget,widget->minimumSize(),widget->maximumSize()});if(widget->minimumWidth()!=width||widget->maximumWidth()!=width)widget->setFixedWidth(width);};
    for(const auto &name:QStringList{"StatusNotifier_statusNotifierWidget","StatusNotifier_fixedWidget"}){
        auto *row=home->findChild<QWidget*>(name);if(!row||!row->layout())continue;
        auto *layout=row->layout();const auto minimum=gridMinimum();const auto maximum=gridMaximum();const auto fixed=gridFixed();
        if(!layout->inherits("UKUi::GridLayout")||!minimum||!maximum||!fixed)continue;
        if(!hosts.contains(row))hosts.insert(row,{row,minimum(layout).width(),maximum(layout).width()});
        if(minimum(layout).width()!=25||maximum(layout).width()!=25)fixed(layout,25);
        const int width=layout->count()*25;widthFor(row,width);total+=width;
    }
    if(total>0){widthFor(home,total);QWidget *area=home->parentWidget();while(area&&!area->inherits("StatusNotiferScrollArea"))area=area->parentWidget();if(area)widthFor(area,total);}
    auto *nextCluster=home->window()->findChild<QWidget*>("aiStationCluster");
    if(nextCluster && !nextCluster->isVisible())nextCluster=nullptr;
    if(cluster!=nextCluster){
        if(cluster){cluster->setProperty("liquidUnifiedStatus",false);cluster->update();}
        cluster=nextCluster;
    }
    QWidget *surface=home;
    QRect area(0,(home->height()-qMin(36,home->height()))/2,home->width(),qMin(36,home->height()));
    int separator=0;
    auto *orb=cluster?cluster->findChild<QWidget*>("aiStationOrb"):nullptr;
    if(cluster && orb){
        // Paint on the nearest shared ancestor, underneath the OEM tray and
        // calendar wrappers. They retain all native event routing and layouts.
        while(surface && !surface->isAncestorOf(cluster))surface=surface->parentWidget();
        if(!surface)surface=home->window();
        const QPoint tray=home->mapTo(surface,QPoint());
        const QPoint station=cluster->mapTo(surface,QPoint());
        const int top=station.y()+(cluster->height()-36)/2;
        area=QRect(tray.x(),top,station.x()+orb->x()-8-tray.x()+1,36);
        separator=station.x()-tray.x()+3;
        if(!cluster->property("liquidUnifiedStatus").toBool()){cluster->setProperty("liquidUnifiedStatus",true);cluster->update();}
    }
    if(capsule && capsule->parentWidget()!=surface){delete capsule;capsule.clear();}
    if(!capsule){capsule=new Capsule(surface);capsule->lower();capsule->show();}
    if(capsule->geometry()!=area)capsule->setGeometry(area);
    if(capsule->property("separatorX").toInt()!=separator){capsule->setProperty("separatorX",separator);capsule->update();}
    applying=false;
}
bool PanelSystemControls::eventFilter(QObject *object,QEvent *event){
    // OEM paintEvent unconditionally resets every item to a square. Draw the
    // current native icon ourselves so compact geometry remains stable.
    if(event->type()==QEvent::Paint&&originals.contains(qobject_cast<QAbstractButton*>(object))&&qApp->property("liquidSystemControlsEnabled").toBool()){
        auto *button=qobject_cast<QAbstractButton*>(object);QPainter painter(button);painter.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
        const bool light=LquiEffects::lightGlass();
        if(button->isDown()){painter.setPen(Qt::NoPen);painter.setBrush(light?QColor(20,38,58,24):QColor(155,195,230,40));painter.drawRoundedRect(button->rect().adjusted(1,3,-1,-3),7,7);}
        const int size=qMin(20,qMax(16,button->iconSize().width()));const QPixmap icon=readableIcon(button,qCeil(size*button->devicePixelRatioF()));painter.drawPixmap(QRect((button->width()-size)/2,(button->height()-size)/2,size,size),icon);
        if(button->hasFocus()){painter.setPen(light?QColor(29,116,216,150):QColor(160,215,245,140));painter.setBrush(Qt::NoBrush);painter.drawRoundedRect(button->rect().adjusted(1,3,-2,-4),6,6);}
        return true;
    }
    if(applying)return false;
    if(object==qApp&&event->type()==QEvent::DynamicPropertyChange){const auto name=static_cast<QDynamicPropertyChangeEvent*>(event)->propertyName();if(name=="liquidSystemControlsEnabled"||name=="liquidDockTemperature"||name=="liquidDockBandwidth"||name=="liquidDockClaudeQuota")schedule();return false;}
    if(pressedButton){
        const auto evType=event->type();
        if((object==pressedButton&&(evType==QEvent::Hide||evType==QEvent::UngrabMouse||(evType==QEvent::EnabledChange&&!pressedButton->isEnabled())))
            ||(object==pressedButton->window()&&(evType==QEvent::WindowDeactivate||evType==QEvent::Hide))){
            clearPressed(true);
        }
    }
    auto *widget=qobject_cast<QWidget*>(object);if(!widget)return false;
    QString page=widget->property("liquidSystemPage").toString();
    // Overflow items keep their OEM geometry and are not in the main-window
    // sync set. Route their primary action too, without compacting that popup.
    if(page.isEmpty()&&widget->inherits("StatusNotifierButton"))page=role(widget);
    const auto type=event->type();
    const bool input=type==QEvent::Enter||type==QEvent::FocusIn||type==QEvent::MouseButtonPress||
        type==QEvent::MouseButtonDblClick||type==QEvent::MouseMove||type==QEvent::MouseButtonRelease||
        type==QEvent::KeyPress||type==QEvent::KeyRelease;
    if(input && !page.isEmpty() && LquiControl::enabled()){
        auto *button=qobject_cast<QAbstractButton*>(widget);
        if(!button)return false;
        QWidget *window=widget->window();
        const bool overflow=!window->inherits("UKUIPanel") && (window->objectName()=="liquidTrayOverflow" || window->windowType()==Qt::Popup);
        QWidget *anchor=widget;
        for(auto *parent=widget;parent;parent=parent->parentWidget()){
            if(parent->objectName()=="StatusNotifier_outwidget"){anchor=parent;break;}
            if(parent==window)break;
        }
        if(overflow){
            // An overflow popup is a separate window. Anchor to the tray that
            // opened it, including when it belongs to a secondary panel.
            for(auto *parent=window->parentWidget();parent;parent=parent->parentWidget()){
                if(!parent->window()->inherits("UKUIPanel"))continue;
                if(auto *tray=parent->window()->findChild<QWidget*>("StatusNotifier_outwidget"))anchor=tray;
                break;
            }
            if(anchor==widget && home && home->window()->windowHandle() && window->windowHandle()
                    && home->window()->windowHandle()->screen()==window->windowHandle()->screen())anchor=home;
        }
        const QRect area(anchor->mapToGlobal(QPoint()),anchor->size());
        if(!overflow && (type==QEvent::Enter||type==QEvent::FocusIn))LquiControl::prepare(page,area);
        const auto activate=[&]{
            const auto revision=++activationRevision;
            if(overflow){
                window->hide();
                QTimer::singleShot(140,this,[this,revision,page,area]{if(revision==activationRevision)LquiControl::open(page,area);});return true;
            }
            return LquiControl::open(page,area);
        };
        if(type==QEvent::MouseButtonPress||type==QEvent::MouseButtonDblClick){
            auto *mouse=static_cast<QMouseEvent*>(event);
            if(mouse->button()==Qt::LeftButton){
                // Qt delivers the second fast press as MouseButtonDblClick.
                // Restart press tracking and consume it so it cannot leak to OEM UI.
                if(pressedButton&&pressedButton!=button)clearPressed(true);
                pressedButton=button;
                pressGlobalPos=TrayDrag::globalMousePoint(button,mouse);
                pressCancelled=false;
                button->setDown(true);
                event->accept();return true;
            }
        }
        if(type==QEvent::MouseMove){
            auto *mouse=static_cast<QMouseEvent*>(event);
            if(mouse->buttons()&Qt::LeftButton){
                if(overflow&&pressedButton==button&&!button->isDown()){
                    clearPressed(false);
                }else if(pressedButton==button&&!pressCancelled){
                    if(TrayDrag::exceeds(pressGlobalPos,TrayDrag::globalMousePoint(button,mouse),button->size())){
                        // Option A: suppress drag on fused system controls and cancel click.
                        pressCancelled=true;
                        button->setDown(false);
                    }
                }
                // Always consume left-held moves (below and above threshold) so
                // OEM never runs mouseMoveEvent against its stale drag origin.
                event->accept();return true;
            }
            if(pressedButton==button){
                clearPressed(true);
            }
        }
        if(type==QEvent::MouseButtonRelease){
            auto *mouse=static_cast<QMouseEvent*>(event);
            if(mouse->button()==Qt::LeftButton){
                const bool wasTracked=(pressedButton==button);
                const bool withinThreshold=wasTracked&&!pressCancelled
                    &&!TrayDrag::exceeds(pressGlobalPos,TrayDrag::globalMousePoint(button,mouse),button->size());
                const bool click=button->isDown()&&(wasTracked?withinThreshold:button->rect().contains(mouse->pos()));
                clearPressed(true);
                if(click)activate();
                event->accept();return true;
            }
        }
        if(type==QEvent::KeyPress||type==QEvent::KeyRelease){
            auto *key=static_cast<QKeyEvent*>(event);
            if(key->key()==Qt::Key_Return||key->key()==Qt::Key_Enter||key->key()==Qt::Key_Space){if(type==QEvent::KeyRelease&&!key->isAutoRepeat())activate();event->accept();return true;}
        }
    }
    const bool related=widget==home||widget==cluster||widget->objectName()=="aiStationOrb"||widget->objectName()=="ukui-panel_plugin_QFrame_calendar"||widget->inherits("StatusNotifierButton")||widget->inherits("UKUIPanel")||widget->objectName().startsWith("StatusNotifier_");
    if(related&&(event->type()==QEvent::Move||event->type()==QEvent::Hide||event->type()==QEvent::Resize||event->type()==QEvent::LayoutRequest||event->type()==QEvent::Show||event->type()==QEvent::ChildPolished))schedule();
    return false;
}
