#pragma once
#include <QObject>
#include <QPointer>
#include <QHash>
#include <QSet>
#include <QImage>
#include <QDialog>
#include "LiquidSurface.h"
#include "LiquidOpticsRenderer.h"
#include "WallpaperBackdrop.h"
#include "../../../shared/effects/EffectsPolicy.h"
#include <QFileSystemWatcher>
#include <QTimer>
class QWidget;
class QMenu;
class PanelMaterialJob;
class PanelNotificationHistory;
class PanelController final : public QObject {
public:
    explicit PanelController(QObject *parent);
protected:
    bool eventFilter(QObject *,QEvent *) override;
private:
    void attach(QWidget *);
    void addMenu(QMenu *);
    void settingsDialog(QWidget *);
    void applyMaterialPreset(const QString &);
    enum class ResetScope { Layout, Interaction, Page, All };
    void resetDefaults(QWidget *, ResetScope);
    void apply(bool materialChanged = true);
    void flushPreview();
    void saveConfiguration();
    void refreshBackdrop(bool force = true);
    void updateWallpaperWatchers();
    void syncOutline(QWidget *);
    void updatePointer(QWidget *,const QPointF &);
    void invalidateMaterial(QWidget *);
    void setMetricVisible(const char *property, const QString &key, bool show);
    QString configFile() const;
    bool effectiveReducedMotion() const { return LquiEffects::reducedMotion(m_reducedMotion); }
    bool effectiveEnabled() const { return m_enabled && LquiEffects::glassMaterial(); }
    bool m_enabled=true, m_reducedMotion=false, m_followWallpaper=true;
    bool m_dockAdaptive=true,m_dockClickFeedback=true,m_dockMagnification=false;
    bool m_dockHoverBubble=true;
    LiquidPopup::SurfaceStyle m_surface;
    qreal m_refraction=3.5;
    qreal m_clarity=0, m_liquidStrength=1, m_transparency=.35;
    bool m_seeThrough=false;
    qreal m_chroma=.48;
    QString m_materialStyle=QStringLiteral("liquid");
    qreal m_pointerHighlight=.16;
    WallpaperBackdrop m_wallpaper;
    bool m_wallpaperLoading = false, m_wallpaperPending = false, m_wallpaperForce = false;
    QFileSystemWatcher m_wallpaperWatcher;
    QTimer m_wallpaperRefresh;
    QTimer m_hoverRefresh;
    QTimer m_previewRefresh;
    QTimer m_configSave;
    bool m_pendingMaterial=false;
    QHash<QWidget *,QPointF> m_pointers;
    QHash<QWidget *,QRegion> m_pointerDamage;
    QHash<QWidget *,QImage> m_cache;
    QSet<QWidget *> m_materialDirty;
    QHash<QWidget *,PanelMaterialJob *> m_preparations;
    QHash<QWidget *,QRegion> m_originalMasks;
    PanelNotificationHistory *m_notifications=nullptr;
    QPointer<QDialog> m_dialog;
    quint64 m_paints=0, m_builds=0, m_dirtyPixels=0;
};
