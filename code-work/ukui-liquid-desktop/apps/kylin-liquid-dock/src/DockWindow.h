#pragma once
#include "DockFaces.h"
#include "DockGeometry.h"
#include "EwmhWindowTracker.h"
#include "PanelStrutManager.h"
#include "PinnedApps.h"
#include "PopupBridge.h"
#include "SniPolicy.h"
#include "StationMetrics.h"
#include "TrayHostService.h"
#include "CohesiveGlass.h"
#include "WallpaperBackdrop.h"
#include <QWidget>
#include <QVector>
#include <memory>
class QHBoxLayout;
class QTimer;

class DockWindow final : public QWidget {
    Q_OBJECT
public:
    explicit DockWindow();
    int pinnedCount() const { return pinned_.size(); }
    int runningTaskCount() const;
    int visibleTrayCount() const { return visibleTray_.size(); }
    int overflowTrayCount() const { return overflowTray_.size(); }

protected:
    void paintEvent(QPaintEvent *) override;
    void showEvent(QShowEvent *) override;
    void resizeEvent(QResizeEvent *) override;

private:
    void loadStyle();
    void loadPins();
    void loadSniRules();
    void placeOnScreen();
    void rebuildGlass();
    void rebuildTasks();
    void rebuildTray();
    void sampleMetrics();
    void handleTaskClick(const DockTask &task);
    void handleTaskMenu(TaskSlotButton *button, const DockTask &task);
    void handleSystemLeft(const TrayItem &item, QWidget *anchor);
    SniIdentity identityOf(const TrayItem &item) const;
    QIcon iconForTask(const DockTask &task) const;
    int contentWidth() const;
    void dumpDiagnostics() const;
    void pinChromeWidgets();

    int logicalHeight_ = 48;
    bool centered_ = true;
    int centeredPercent_ = 61;
    int maxPercent_ = 94;
    qreal radius_ = 24;
    qreal transparency_ = 0.18;
    QImage glass_;
    WallpaperBackdrop wallpaper_;
    LiquidOpticsRenderer optics_;
    PanelStrutManager strut_;
    EwmhWindowTracker tracker_;
    TrayHostService tray_;
    PopupBridge popups_;
    StationMetrics metrics_;
    SniRules sniRules_;
    QVector<PinnedApp> pinned_;
    QVector<DockTask> tasks_;
    QVector<TrayItem> visibleTray_;
    QVector<TrayItem> overflowTray_;
    QHBoxLayout *tasksLayout_ = nullptr;
    QHBoxLayout *systemLayout_ = nullptr;
    StartOrbButton *start_ = nullptr;
    CapsuleBar *capsule_ = nullptr;
    SystemIconButton *chevron_ = nullptr;
    MetricsFace *readout_ = nullptr;
    ClockFace *clock_ = nullptr;
    AiOrbButton *ai_ = nullptr;
    TrayDrawer *drawer_ = nullptr;
    QTimer *trayDebounce_ = nullptr;
    QVector<TaskSlotButton *> taskButtons_;
    QVector<SystemIconButton *> systemButtons_;
};
