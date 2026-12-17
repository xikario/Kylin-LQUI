#pragma once
#include "PanelStrutMath.h"
#include "XcbSession.h"
#include <QObject>
#include <QPointer>
#include <memory>
class QWidget;
class QScreen;

class PanelStrutManager final : public QObject {
    Q_OBJECT
public:
    explicit PanelStrutManager(QWidget *panel, QObject *parent = nullptr);
    void setLogicalHeight(int logicalHeight);
    void setTargetScreen(QScreen *screen);
    void apply();
    StrutPartial lastStrut() const { return last_; }
    int virtualRootPhysicalHeight() const { return rootHeight_; }

private:
    PhysRect physicalRect(const QScreen *screen) const;
    int x11RootHeight() const;
    void connectScreen(QScreen *screen);
    QPointer<QWidget> panel_;
    QPointer<QScreen> screen_;
    std::unique_ptr<XcbSession> xcb_;
    int logicalHeight_ = 48;
    int rootHeight_ = 0;
    StrutPartial last_;
};
