#include "DockIconPaint.h"
#include "../../../shared/icon-style/OpticalIcon.h"
#include <QPainter>
#include <QPixmapCache>
#include <QToolButton>
#include <QStyleOptionToolButton>
#include <QtMath>

namespace {
// The OEM taskbar sets the dynamic property "urgent" on a task button when its
// window asks for attention. Collapsed windows are siblings of the group leader.
bool dockUrgent(const QWidget *widget) {
    // Managed groups own the reminder phase even while a native window is urgent.
    const QVariant messageDot=widget->property("liquidDockTrayAttention");
    if(messageDot.isValid())return messageDot.toBool();
    if(widget->property("urgent").toBool())return true;
    const QWidget *group=widget->parentWidget();
    if(group && group->inherits("UKUITaskGroup"))
        for(const auto *button:group->findChildren<QToolButton *>(QString(),Qt::FindDirectChildrenOnly))
            if(button->property("urgent").toBool())return true;
    return false;
}
// Keep the badge attached to the scaled artwork under hover and press.
void paintAttentionDot(QPainter *painter,const QRectF &icon) {
    const qreal radius=qBound(2.5,qMin(icon.width(),icon.height())*.105,3.5);
    const QPointF center(icon.right()-radius*.75,icon.top()+radius*.75);
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(QPen(QColor(62,45,12,200),.85));
    painter->setBrush(QColor("#ffca3a"));
    painter->drawEllipse(center,radius,radius);
    painter->restore();
}
}

bool paintDockIcon(const QWidget *widget,const QStyleOptionToolButton *tool,QPainter *painter) {
    painter->save();
    const int base=widget->property("liquidDockIconSize").toInt();
    const qreal scale=qBound(.80,widget->property("liquidDockScale").toDouble(),1.35);
    if(tool->toolButtonStyle==Qt::ToolButtonIconOnly&&!tool->icon.isNull()) {
        const bool magnify=widget->window()->property("liquidDockHoverMagnification").toBool();
        const int inset=magnify?1:qMax(1,qRound(base*.12));
        const qreal size=qMax(1.,qMin(qreal(qMin(widget->width()-inset,widget->height()-(magnify?4:6))),base*scale));
        // Request one stable raster at the largest displayed size.
        // Asking the icon theme for a new integer size every frame
        // switches raster variants and makes high-DPI icons jump.
        const int pixels=qCeil(base*1.35*widget->devicePixelRatioF());
        const auto mode=tool->state.testFlag(QStyle::State_Enabled)?QIcon::Normal:QIcon::Disabled;
        const auto state=tool->state.testFlag(QStyle::State_On)?QIcon::On:QIcon::Off;
        const QString key=QStringLiteral("liquid-dock-%1-%2-%3-%4-%5").arg(tool->icon.cacheKey()).arg(pixels).arg(int(mode)).arg(int(state)).arg(LquiIcon::revision());
        QPixmap pixmap;
        if(!QPixmapCache::find(key,&pixmap)) {
            pixmap=LquiIcon::raster(tool->icon,pixels,mode,state);
            QPixmapCache::insert(key,pixmap);
        }
        if(!pixmap.isNull()) {
            QPointF center=QRectF(tool->rect).center();
            center.ry()-=widget->property("liquidDockLift").toDouble();
            if(tool->state.testFlag(QStyle::State_Sunken))center+=QPointF(widget->style()->pixelMetric(QStyle::PM_ButtonShiftHorizontal,tool,widget),widget->style()->pixelMetric(QStyle::PM_ButtonShiftVertical,tool,widget));
            const QSizeF extent=QSizeF(pixmap.size()).scaled(QSizeF(size,size),Qt::KeepAspectRatio);
            painter->setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
            const QRectF artwork(center-QPointF(extent.width()/2,extent.height()/2),extent);
            painter->drawPixmap(artwork,pixmap,QRectF(pixmap.rect()));
            if(dockUrgent(widget))paintAttentionDot(painter,artwork);
            painter->restore();return true;
        }
    }
    painter->restore();
    return false;
}
