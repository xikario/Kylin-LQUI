#pragma once
#include <QApplication>
#include <QMouseEvent>
#include <QPointF>
#include <QSize>
#include <QString>
#include <QWidget>
#include <QtGlobal>
#include <cmath>

namespace TrayDrag {

inline QPointF globalMousePoint(const QWidget *widget, const QMouseEvent *event) {
    if (!event) return {};
    if (!widget) return event->screenPos();
    // Derive from the widget's global origin + localPos() so 5-arg synthetic
    // QMouseEvent instances (whose screenPos falls back to QCursor::pos())
    // match real X11 and 6-arg synthetic events in logical pixels.
    return QPointF(widget->mapToGlobal(QPoint())) + event->localPos();
}

inline qreal thresholdFor(const QSize &size) {
    const int side = (size.isValid() && size.width() > 0 && size.height() > 0)
        ? qMin(size.width(), size.height()) : 0;
    return qMax<qreal>(QApplication::startDragDistance(), 0.5 * qreal(side));
}

inline qreal distance(const QPointF &a, const QPointF &b) {
    return std::hypot(a.x() - b.x(), a.y() - b.y());
}

inline bool exceeds(const QPointF &pressGlobal, const QPointF &nowGlobal, const QSize &size) {
    return distance(pressGlobal, nowGlobal) >= thresholdFor(size);
}

inline QString systemRole(const QWidget *widget) {
    if (!widget) return {};
    const QString identity = widget->accessibleName();
    if (identity.endsWith(QLatin1String("_ukui-sidebar"))) return QStringLiteral("notifications");
    if (identity.endsWith(QLatin1String("_kylin-nm"))) return QStringLiteral("wifi");
    if (identity.endsWith(QLatin1String("_ukui-volume-control-applet-qt"))) return QStringLiteral("sound");
    if (identity.endsWith(QLatin1String("_ukui-power-manager-tray"))) return QStringLiteral("power");
    if (identity.endsWith(QLatin1String("_ukui-bluetooth"))) return QStringLiteral("bluetooth");
    return {};
}

}
