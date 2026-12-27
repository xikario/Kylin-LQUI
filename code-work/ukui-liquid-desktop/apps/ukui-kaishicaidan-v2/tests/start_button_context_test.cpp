#include "StartButton.h"
#include "StartMenu.h"

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>
#include <X11/Xlib.h>
#undef KeyPress

extern "C" int XTestFakeButtonEvent(Display *, unsigned int, Bool, unsigned long);
extern "C" int XTestFakeMotionEvent(Display *, int, int, int, unsigned long);

class StartButtonContextTest : public QObject {
    Q_OBJECT

    static bool visible(const StartButton &button)
    {
        return button.m_contextMenu && button.m_contextMenu->isVisible();
    }

    QTemporaryDir m_home;

private slots:
    void initTestCase()
    {
        QVERIFY(m_home.isValid());
        qputenv("HOME", m_home.path().toUtf8());
        qputenv("XDG_CONFIG_HOME", m_home.filePath("config").toUtf8());
        qputenv("XDG_DATA_HOME", m_home.filePath("data").toUtf8());
        qputenv("XDG_CACHE_HOME", m_home.filePath("cache").toUtf8());
    }

    void deactivationAndEscape()
    {
        StartMenu menu;
        StartButton button(&menu);
        button.Open(20, 20);
        QVERIFY(visible(button));
        QVERIFY(button.m_contextWatchTimer.isActive());
        button.m_contextElapsed.restart();
        QEvent deactivate(QEvent::ApplicationDeactivate);
        button.eventFilter(qApp, &deactivate);
        QVERIFY(visible(button)); // Opening itself may briefly deactivate the app.
        QTest::qWait(170);
        QApplication::sendEvent(qApp, &deactivate);
        QVERIFY(!visible(button));
        QVERIFY(!button.m_contextWatchTimer.isActive());
        QVERIFY(!menu.property("contextMenuOpen").toBool());

        button.Open(20, 20);
        QVERIFY(visible(button));
        QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(button.m_contextMenu, &escape);
        QVERIFY(!visible(button));
        QVERIFY(!button.m_contextWatchTimer.isActive());
    }

    void outsideClickInApplication()
    {
        StartMenu menu;
        StartButton button(&menu);
        button.Open(20, 20);
        QVERIFY(visible(button));
        const QPoint outside = button.m_contextMenu->geometry().bottomRight() + QPoint(10, 10);
        QMouseEvent click(QEvent::MouseButtonPress, QPointF(0, 0), QPointF(outside),
                          Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QWidget otherWindow;
        QApplication::sendEvent(&otherWindow, &click);
        QVERIFY(!visible(button));
        QVERIFY(!button.m_contextWatchTimer.isActive());
    }

    void waitsForReleaseAndPollsOutsideClick()
    {
        if (QGuiApplication::platformName() != "xcb")
            QSKIP("Requires the private Xvfb display");
        std::unique_ptr<Display, decltype(&XCloseDisplay)> display(XOpenDisplay(nullptr), &XCloseDisplay);
        QVERIFY(display);
        auto press = [&](unsigned int mouseButton, bool down) {
            XTestFakeButtonEvent(display.get(), mouseButton, down, CurrentTime);
            XSync(display.get(), False);
        };
        StartMenu menu;
        StartButton button(&menu);
        // A different X11 client owns the grab, as when the panel opened the menu.
        QCOMPARE(XGrabPointer(display.get(), DefaultRootWindow(display.get()), False,
                             ButtonPressMask | ButtonReleaseMask, GrabModeAsync, GrabModeAsync,
                             None, None, CurrentTime), GrabSuccess);
        press(3, true);
        button.Open(20, 20);
        button.Open(60, 60); // Only the latest position should be used.
        QTest::qWait(70);
        const bool waited = !visible(button) && button.m_contextReleaseTimer.isActive();
        press(3, false);
        QVERIFY(waited);
        QTRY_VERIFY(visible(button));
        QCOMPARE(button.m_contextMenu->pos(), QPoint(60, 60));
        QVERIFY(!button.m_contextReleaseTimer.isActive());
        QTest::qWait(120);

        // This press goes to the other X11 client, so only polling can dismiss the menu.
        XTestFakeMotionEvent(display.get(), -1, 1000, 600, CurrentTime);
        press(1, true);
        QTest::qWait(125);
        press(1, false);
        QVERIFY(!visible(button));
        QVERIFY(!button.m_contextWatchTimer.isActive());
        QVERIFY(!button.m_contextDisplay);
    }
};

QTEST_MAIN(StartButtonContextTest)
#include "start_button_context_test.moc"
