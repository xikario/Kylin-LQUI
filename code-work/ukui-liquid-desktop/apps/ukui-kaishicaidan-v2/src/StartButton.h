#pragma once

#include <QWidget>
#include <QTimer>
#include <QElapsedTimer>
#include <QMenu>

class StartMenu;
class QSocketNotifier;

class StartButton : public QWidget {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface","org.ukui.LiquidLauncherContext")
public:
    explicit StartButton(StartMenu *menu,bool nativeIntegration=false);
    ~StartButton() override;

    void positionOnTaskbar();
    void applyX11Immunity();
public slots:
    Q_SCRIPTABLE void Open(int x,int y);
    Q_SCRIPTABLE void Toggle();
    Q_SCRIPTABLE QString State() const;

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void changeEvent(QEvent *) override;
    void enterEvent(QEvent *) override;
    void leaveEvent(QEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    friend class StartButtonContextTest;
    void watchTaskbar();
    void setNativeMode(bool enabled);
    void readTaskbarEvents();
    void watchPanelWindow(unsigned long window);
    void showContextMenu(const QPoint &pos);
    void popupContextMenuWhenReleased();
    void watchContextMenuPointer();
    void stopContextMenuWatch();
    Qt::MouseButtons queryPointer(QPoint *globalPos = nullptr) const;
    void openTerminalAsAdmin();
    bool isPointInMenuOrSubmenus(const QPoint &globalPos) const;

    void *m_watchDisplay = nullptr;
    unsigned long m_panelWindow = 0, m_panelFrame = 0, m_clientListAtom = 0;
    QSocketNotifier *m_panelNotifier = nullptr;
    QTimer m_repositionTimer;
    StartMenu *m_menu = nullptr;
    bool m_hovered = false;
    quint64 m_hoverGeneration = 0;
    QTimer *m_immunityTimer = nullptr;
    QMenu *m_contextMenu = nullptr;
    void *m_contextDisplay = nullptr;
    QTimer m_contextReleaseTimer, m_contextWatchTimer;
    QElapsedTimer m_contextElapsed;
    QPoint m_contextPos;
    Qt::MouseButtons m_contextButtons = Qt::NoButton;
    bool m_nativeMode=false,m_screenHooks=false;
    quint64 m_contextCount=0,m_toggleCount=0;
    quint64 m_bridgeRevision=0;
};
