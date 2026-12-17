#pragma once
#include <QLayout>
#include <QLayoutItem>
#include <QPoint>
#include <QWidget>

// takeAt() leaves the widget parented at its last geometry. deleteLater() then
// paints that orphan at (0,0) over the start orb until the event loop runs.
inline int discardLayoutWidgets(QLayout *layout)
{
    if (!layout)
        return 0;
    int removed = 0;
    while (QLayoutItem *item = layout->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            widget->hide();
            widget->setParent(nullptr);
            widget->deleteLater();
            ++removed;
        }
        delete item;
    }
    return removed;
}

inline bool widgetIsOrphanOverlay(const QWidget *widget, const QWidget *host)
{
    if (!widget || !host)
        return false;
    return widget->parentWidget() == host && widget->pos() == QPoint(0, 0) && !widget->isHidden()
        && widget->layout() == nullptr && host->layout() && host->layout()->indexOf(const_cast<QWidget *>(widget)) < 0;
}
