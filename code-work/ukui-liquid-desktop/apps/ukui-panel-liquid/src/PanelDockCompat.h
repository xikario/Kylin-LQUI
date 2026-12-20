#pragma once
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QElapsedTimer>
#include <QHash>
#include <QVariant>
#include <QSize>
#include <QPoint>
#include <QVector>
#include "DockLayoutMath.h"
#include "LanxinTray.h"
#include "WeChatBadge.h"
#include "DockWindowFocus.h"
class QWidget;
class QScrollArea;
class QAbstractButton;
class QStyle;
class QLayout;
class DockHoverBubble;

class PanelDockCompat final:public QObject {
    Q_OBJECT
public:
    explicit PanelDockCompat(QWidget *panel);
    ~PanelDockCompat() override;
    Q_INVOKABLE void schedule();
    void notificationReceived(const QString &application);
protected:
    bool eventFilter(QObject *,QEvent *) override;
private slots:
    void nativePanelRealigned();
    void updateActiveGroup();
    void trayIconReady();
private:
    struct Saved {QSize minimum,maximum,icon;QPointer<QStyle> style;QVariant animation,highlight;bool noSystemBackground;};
    struct Group {
        QPointer<QWidget> widget;
        QVector<QPointer<QAbstractButton>> buttons;
        QString appId;
        QVector<qulonglong> windows;
    };
    struct Reminder {qint64 start=-1,deadline=0;bool lit=false,startsLit=true;};
    void attach();
    void apply();
    void restore();
    void remember(QWidget *);
    void watchTrayButton(QWidget *);
    void updateTrayAttention(QAbstractButton *);
    void syncWeChatBadgeSource();
    QString appId(QWidget *group);
    QString displayNameForGroup(QWidget *group, QWidget *button);
    QWidget *bubbleTarget(QWidget *widget, QString *titleOut, int *windowsOut);
    bool handleBubbleEvent(QObject *object, QEvent *event);
    void suppressNativeCustomToolTips();
    void hideBubbleNow();
    bool appForeground(const QString &id) const;
    void startMessageReminder(const QString &id);
    bool syncMessageFocus();
    void clearMessageReminder(const QString &id);
    void advanceMessageReminder();
    void refreshTrayAttention();
    void updatePointer(const QPoint &global,bool allowed=true);
    void frame();
    void feedback(QWidget *button,bool pressed);
    void resetWave();
    bool enabled() const;
    bool decorativeMotion() const;
    struct Indicator {qreal width=0,mix=0,targetWidth=0,targetMix=0;};
    Indicator &indicatorFor(QAbstractButton *);
    bool advanceIndicators(qreal dt);
    QPointer<QWidget> m_panel,m_container,m_pages,m_content;
    QPointer<QScrollArea> m_bar;
    QPointer<QWidget> m_nativeOwner;
    void (*m_nativeRealign)(QWidget *)=nullptr;
    QSize m_nativePanelSize,m_nativeContainerSize;
    qreal m_nativeDpr=0;
    int m_nativeDirection=-1;
    QVariant m_nativePosition;
    bool m_nativeForwarding=false;
    QVector<Group> m_groups;
    QHash<QWidget*,Saved> m_saved;
    QTimer m_pending,m_frame;
    QPointer<QAbstractButton> m_weChatTray;
    QHash<QAbstractButton *,bool> m_trayNeedsAttention;
    QHash<QAbstractButton *,Indicator> m_indicators;
    QElapsedTimer m_lastWeChatBlank,m_weChatBurstStart,m_recentWeChatAlert,m_pendingBadgeRise;
    WeChatBadge m_weChatBadge;
    QTimer m_messageFlash;
    QElapsedTimer m_messageClock;
    QHash<QString,Reminder> m_reminders;
    QHash<QString,QStringList> m_appAliases;
    QHash<QString,QString> m_displayNames;
    QPointer<DockHoverBubble> m_bubble;
    QPointer<QWidget> m_suppressedBubbleTarget;
    QElapsedTimer m_bubbleClickSuppress;
    DockWindowFocus m_windowFocus;
    LanxinTray m_lanxinTray;
    bool m_weChatForeground=false;
    QMetaObject::Connection m_trayDestroyed;
    Qt::ScrollBarPolicy m_horizontalPolicy=Qt::ScrollBarAsNeeded;
    Qt::ScrollBarPolicy m_verticalPolicy=Qt::ScrollBarAsNeeded;
    QElapsedTimer m_clock,m_feedbackClock;
    QPointer<QWidget> m_clicked;
    bool m_pressed=false,m_hoverActive=false;
    DockLayout::Metrics m_metrics;
    QSize m_contentMinimum,m_contentMaximum,m_pagesMinimum,m_pagesMaximum;
    bool m_pagesOffscreen=false,m_pagesEnabled=true;
    int m_containerSpacing=-1;
    int m_accessoryWidth=-1;
    int m_lastWidth=-1,m_lastHeight=-1;
    qreal m_target=0;
    QPoint m_pointer;
    quint64 m_batches=0,m_frames=0;
    bool m_applying=false,m_managed=false,m_hidingNativeTip=false;
};
