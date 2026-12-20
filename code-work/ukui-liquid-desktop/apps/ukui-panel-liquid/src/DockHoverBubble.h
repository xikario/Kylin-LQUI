#pragma once
#include <QElapsedTimer>
#include <QPointer>
#include <QRect>
#include <QString>
#include <QTimer>
#include <QWidget>
class QPaintEvent;
class DockHoverBubble final : public QWidget {
public:
    DockHoverBubble();
    void showFor(QWidget *panel, const QRect &anchorGlobal, const QString &title, int windowCount, bool animated, QWidget *anchorWidget = nullptr);
    void scheduleHide();
    void hideImmediate();
    bool isRunning() const { return m_frame.isActive(); }
    bool isGuardActive() const { return m_guard.isActive(); }
    int stripMoves() const { return m_stripMoves; }
    QString currentTitle() const { return m_title; }
    int currentWindows() const { return m_windows; }
protected:
    void paintEvent(QPaintEvent *) override;
private:
    void tick();
    void checkPointer();
    void publish();
    void measureTargets(const QRect &stripRect, const QRect &anchorGlobal);
    QFont titleFont() const;
    QFont badgeFont() const;
    QString badgeLabel() const;
    QPointer<QWidget> m_panel;
    QPointer<QWidget> m_anchorWidget;
    QTimer m_hideTimer, m_frame, m_guard;
    QElapsedTimer m_clock;
    QString m_title;
    int m_windows=0;
    int m_stripMoves=0;
    bool m_above=true;
    bool m_animated=true;
    bool m_hasAnchorWidget=false;
    qreal m_curX=0, m_curW=48, m_curArrow=24;
    qreal m_targetX=0, m_targetW=48, m_targetArrow=24;
    qreal m_opacity=0, m_targetOpacity=0;
};
