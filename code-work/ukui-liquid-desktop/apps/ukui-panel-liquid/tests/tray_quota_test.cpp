#include <QApplication>
#include <QDBusConnection>
#include <QDrag>
#include <QFont>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMouseEvent>
#include <QMimeData>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolButton>
#include <QWidget>
#include <QFrame>
#include "ClaudeQuota.h"
#include "PanelBehavior.h"
#include "PanelSystemControls.h"
#include "TrayDragThreshold.h"

class FakeControlCenter : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kylin.Lqui.ControlCenter")
public:
    int opens = 0;
    QString lastPage;
public slots:
    void Prepare(const QString &, int, int, int, int) {}
    void Open(const QString &page, int, int, int, int) {
        ++opens;
        lastPage = page;
    }
};

class UKUIPanel : public QWidget {
    Q_OBJECT
public:
    using QWidget::QWidget;
};

class StatusNotiferScrollArea : public QFrame {
    Q_OBJECT
public:
    using QFrame::QFrame;
};

class StatusNotifierStorageArrow : public QToolButton {
    Q_OBJECT
public:
    using QToolButton::QToolButton;
};

// Mirrors OEM libstatusnotifier.so: drag origin starts at (0,0) and is ONLY
// updated when mousePressEvent actually reaches this widget; mouseMoveEvent
// starts a drag whenever Manhattan distance from that (possibly stale) origin
// reaches QApplication::startDragDistance().
class StatusNotifierButton : public QToolButton {
    Q_OBJECT
public:
    enum ActionArea { Unknown = 0, Storage = 1, Show = 2, Fixed = 3 };
    using QToolButton::QToolButton;
    void setActionArea(ActionArea area) { m_area = area; }
    void setSortId(const QString &id) { m_id = id; }
    __attribute__((noinline)) ActionArea getActionArea();
    __attribute__((noinline)) int getStatus();
    __attribute__((noinline)) QString hideAbleStatusNotifierButton();
    bool oemDragStarted = false;
    int pressCount = 0;
    int rightReleases = 0;
    QPoint m_dragStart{0, 0};
    void resetCounters() {
        oemDragStarted = false;
        pressCount = 0;
        rightReleases = 0;
    }
protected:
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton) {
            ++pressCount;
            m_dragStart = event->pos();
        }
        QToolButton::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        if ((event->buttons() & Qt::LeftButton)
            && (event->pos() - m_dragStart).manhattanLength() >= QApplication::startDragDistance()) {
            oemDragStarted = true;
            event->accept();
            return;
        }
        QToolButton::mouseMoveEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent *event) override {
        if (event->button() == Qt::RightButton) ++rightReleases;
        QToolButton::mouseReleaseEvent(event);
    }
private:
    ActionArea m_area = Show;
    QString m_id;
};

StatusNotifierButton::ActionArea StatusNotifierButton::getActionArea() { return m_area; }
int StatusNotifierButton::getStatus() { return 1; }
QString StatusNotifierButton::hideAbleStatusNotifierButton() { return m_id; }

namespace {
void sendMouse(QWidget *w, QEvent::Type type, const QPointF &local,
               Qt::MouseButton button, Qt::MouseButtons buttons) {
    const QPointF global = QPointF(w->mapToGlobal(QPoint())) + local;
    QMouseEvent ev(type, local, global, button, buttons, Qt::NoModifier);
    QApplication::sendEvent(w, &ev);
}

QByteArray quotaJson(const QString &reset5h, const QString &reset7d, int rem5 = 100, int rem7 = 58) {
    QJsonArray windows;
    QJsonObject w5{{"name", "5h"}, {"used", 100 - rem5}, {"remaining", rem5}};
    if (!reset5h.isNull()) w5["resetsAt"] = reset5h;
    QJsonObject w7{{"name", "7d"}, {"used", 100 - rem7}, {"remaining", rem7}};
    if (!reset7d.isNull()) w7["resetsAt"] = reset7d;
    windows.append(w5);
    windows.append(w7);
    return QJsonDocument(QJsonObject{{"data", QJsonArray{
        QJsonObject{{"provider", "claude"}, {"windows", windows}}
    }}}).toJson();
}
}

class TrayQuotaTest : public QObject {
    Q_OBJECT
    QTemporaryDir tempHome;
    FakeControlCenter fakeCC;
private slots:
    void initTestCase() {
        QVERIFY(tempHome.isValid());
        qputenv("XDG_CONFIG_HOME", tempHome.path().toUtf8());
        qputenv("LQUI_CONTROL_CENTER_LAUNCHER", "/bin/true");
        auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.registerService("org.kylin.Lqui.ControlCenter"));
        QVERIFY(bus.registerObject("/ControlCenter", &fakeCC, QDBusConnection::ExportAllSlots));
    }

    void quotaCountdownBoundariesAndParsing() {
        const QDateTime now(QDate(2026, 12, 30), QTime(13, 0, 0), Qt::UTC);

        // >= 24h with hours and exact multiple of 24h
        QCOMPARE(ClaudeQuota::countdown(now.addSecs(2 * 86400 + 17 * 3600 + 3599), now), QStringLiteral("2天17小时"));
        QCOMPARE(ClaudeQuota::countdown(now.addSecs(2 * 86400 + 59), now), QStringLiteral("2天"));
        QCOMPARE(ClaudeQuota::countdown(now.addSecs(2 * 86400), now), QStringLiteral("2天"));

        // 1h..24h (always floor; never 4小时59分)
        QCOMPARE(ClaudeQuota::countdown(now.addSecs(4 * 3600 + 59 * 60 + 59), now), QStringLiteral("4小时"));
        QCOMPARE(ClaudeQuota::countdown(now.addSecs(3600), now), QStringLiteral("1小时"));

        // < 1h (minimum 1分)
        QCOMPARE(ClaudeQuota::countdown(now.addSecs(59 * 60 + 59), now), QStringLiteral("59分"));
        QCOMPARE(ClaudeQuota::countdown(now.addSecs(10), now), QStringLiteral("1分"));

        // <= 0 -> 待刷新
        QCOMPARE(ClaudeQuota::countdown(now, now), QStringLiteral("待刷新"));
        QCOMPARE(ClaudeQuota::countdown(now.addSecs(-120), now), QStringLiteral("待刷新"));

        // Invalid -> empty (no brackets)
        QCOMPARE(ClaudeQuota::countdown(QDateTime(), now), QString());

        // Timezone parsing: Z, +08:00, fractional seconds, and naive UTC
        const auto qZ = ClaudeQuota::parse(quotaJson("2026-12-30T17:30:00Z", "2027-01-02T06:00:00.789Z"));
        const auto qOffset = ClaudeQuota::parse(quotaJson("2026-12-31T01:30:00+08:00", "2027-01-02T14:00:00.123+08:00"));
        const auto qNaive = ClaudeQuota::parse(quotaJson("2026-12-30T17:30:00", "2027-01-02T06:00:00"));
        QVERIFY(qZ.valid);
        QCOMPARE(qZ.reset5hAt, QDateTime(QDate(2026, 12, 30), QTime(17, 30, 0), Qt::UTC));
        QCOMPARE(qZ.reset7dAt, QDateTime(QDate(2027, 1, 2), QTime(6, 0, 0), Qt::UTC));
        // Equality ignores sub-second jitter and offset spelling
        QVERIFY(qZ == qOffset);
        QVERIFY(qZ == qNaive);

        // Missing resetsAt -> no brackets
        const auto qNoReset = ClaudeQuota::parse(quotaJson(QString(), "2027-01-02T06:00:00Z", 100, 58));
        QCOMPARE(qNoReset.formatMenuHeader(100, 58, now), QStringLiteral("5h 剩 100% · 7d 剩 58% (2天17小时)"));

        // Width regression check at 14px against the old timestamp format
        QFont font;
        font.setPixelSize(14);
        const QFontMetrics fm(font);
        const int oldExampleW = fm.horizontalAdvance(QStringLiteral("5h 剩 100% · 7d 剩 58% (01-02 07:00)"));
        const int newExampleW = fm.horizontalAdvance(qNoReset.formatMenuHeader(100, 58, now));
        QVERIFY2(newExampleW <= oldExampleW,
                 qPrintable(QString("new=%1 > old=%2").arg(newExampleW).arg(oldExampleW)));

        const auto qBoth = ClaudeQuota::parse(quotaJson("2026-12-30T17:59:00Z", "2027-01-02T06:59:00Z", 42, 58));
        const int oldBothW = fm.horizontalAdvance(QStringLiteral("5h 剩 42% (17:59) · 7d 剩 58% (01-02 06:59)"));
        const int newBothW = fm.horizontalAdvance(qBoth.formatMenuHeader(42, 58, now));
        QVERIFY2(newBothW <= oldBothW,
                 qPrintable(QString("both new=%1 > old=%2").arg(newBothW).arg(oldBothW)));

        // Dynamic countdown updates as `now` advances (simulating 15-min grace period)
        const QString h0 = qBoth.formatMenuHeader(42, 58, now);
        const QString h1 = qBoth.formatMenuHeader(42, 58, now.addSecs(3600));
        QCOMPARE(h0, QStringLiteral("5h 剩 42% (4小时) · 7d 剩 58% (2天17小时)"));
        QCOMPARE(h1, QStringLiteral("5h 剩 42% (3小时) · 7d 剩 58% (2天16小时)"));
    }

    void trayDragSystemIconAndBarGuards() {
        qApp->setProperty("liquidSystemControlsEnabled", true);
        // Install in the exact PanelController order:
        // PanelSystemControls FIRST, PanelBehavior/TrayOverflow SECOND (so LIFO runs TrayOverflow first).
        PanelSystemControls sysControls;
        PanelBehavior behavior(nullptr);

        UKUIPanel panel1, panel2;
        panel1.resize(600, 48); panel1.move(100, 900);
        panel2.resize(600, 48); panel2.move(800, 900);

        auto *p1Row = new QHBoxLayout(&panel1);
        auto *out1 = new QWidget(&panel1); out1->setObjectName("StatusNotifier_outwidget");
        p1Row->addWidget(out1);
        auto *out1Row = new QHBoxLayout(out1);
        auto *area1 = new StatusNotiferScrollArea(out1); out1Row->addWidget(area1);
        auto *area1Row = new QHBoxLayout(area1);
        auto *home1 = new QWidget(area1); home1->setObjectName("StatusNotifier_statusNotifierWidget");
        area1Row->addWidget(home1);
        auto *tray1 = new QHBoxLayout(home1);
        auto *fixed1 = new QWidget(area1); fixed1->setObjectName("StatusNotifier_fixedWidget");
        area1Row->addWidget(fixed1);
        auto *fixed1Row = new QHBoxLayout(fixed1);

        auto *wifi = new StatusNotifierButton(home1);
        wifi->setAccessibleName("sni_kylin-nm");
        wifi->setActionArea(StatusNotifierButton::Show);
        wifi->setFixedSize(25, 36);
        tray1->addWidget(wifi);

        auto *normalMain = new StatusNotifierButton(home1);
        normalMain->setAccessibleName("sni_wechat");
        normalMain->setActionArea(StatusNotifierButton::Show);
        normalMain->setFixedSize(25, 36);
        tray1->addWidget(normalMain);

        auto *normalFixed = new StatusNotifierButton(fixed1);
        normalFixed->setAccessibleName("sni_fixed_app");
        normalFixed->setActionArea(StatusNotifierButton::Fixed);
        normalFixed->setFixedSize(25, 36);
        fixed1Row->addWidget(normalFixed);

        auto *hiddenSys = new StatusNotifierButton(home1);
        hiddenSys->setAccessibleName("sni_ukui-bluetooth");
        hiddenSys->setSortId("bt-1");
        hiddenSys->setActionArea(StatusNotifierButton::Storage);
        hiddenSys->setFixedSize(34, 34);
        tray1->addWidget(hiddenSys);

        auto *arrow1 = new StatusNotifierStorageArrow(home1);
        arrow1->setFixedSize(25, 36);
        tray1->addWidget(arrow1);

        // Secondary panel with its own non-system button
        auto *p2Row = new QHBoxLayout(&panel2);
        auto *home2 = new QWidget(&panel2); home2->setObjectName("StatusNotifier_statusNotifierWidget");
        p2Row->addWidget(home2);
        auto *tray2 = new QHBoxLayout(home2);
        auto *bar2Btn = new StatusNotifierButton(home2);
        bar2Btn->setAccessibleName("sni_panel2_app");
        bar2Btn->setActionArea(StatusNotifierButton::Show);
        bar2Btn->setFixedSize(25, 36);
        tray2->addWidget(bar2Btn);
        auto *arrow2 = new StatusNotifierStorageArrow(home2);
        arrow2->setFixedSize(25, 36);
        tray2->addWidget(arrow2);

        panel1.show();
        panel2.show();
        QTest::qWait(120);
        sysControls.sync();
        QTest::qWait(60);

        // 1. System icon on bar (25x36): 1px jitter and (7,7) diagonal (hypot ~9.9 < T)
        // must NOT trigger OEM stale-(0,0) drag and MUST activate control center on release.
        const int dragDist = QApplication::startDragDistance();
        const qreal t25 = TrayDrag::thresholdFor(wifi->size());
        QVERIFY(t25 >= dragDist);
        const QPointF c = wifi->rect().center();

        fakeCC.opens = 0; wifi->resetCounters();
        sendMouse(wifi, QEvent::MouseButtonPress, c, Qt::LeftButton, Qt::LeftButton);
        sendMouse(wifi, QEvent::MouseMove, c + QPointF(1, 0), Qt::NoButton, Qt::LeftButton);
        sendMouse(wifi, QEvent::MouseMove, c + QPointF(7, 7), Qt::NoButton, Qt::LeftButton);
        QVERIFY(!wifi->oemDragStarted);
        QVERIFY(wifi->isDown());
        sendMouse(wifi, QEvent::MouseButtonRelease, c + QPointF(7, 7), Qt::LeftButton, Qt::NoButton);
        QTRY_COMPARE(fakeCC.opens, 1);
        QCOMPARE(fakeCC.lastPage, QStringLiteral("wifi"));
        QVERIFY(!wifi->isDown());

        // 2. Release slightly outside 25px width while total movement < T still clicks!
        fakeCC.opens = 0; wifi->resetCounters();
        const QPointF edgeStart(23, 18);
        const QPointF outsideEnd(27, 18); // 4px outside rect, total 4px < T
        sendMouse(wifi, QEvent::MouseButtonPress, edgeStart, Qt::LeftButton, Qt::LeftButton);
        sendMouse(wifi, QEvent::MouseMove, outsideEnd, Qt::NoButton, Qt::LeftButton);
        sendMouse(wifi, QEvent::MouseButtonRelease, outsideEnd, Qt::LeftButton, Qt::NoButton);
        QTRY_COMPARE(fakeCC.opens, 1);
        QVERIFY(!wifi->oemDragStarted);
        QVERIFY(!wifi->isDown());

        // 3. Option A: movement >= T cancels click, clears isDown() immediately, never drags OEM
        fakeCC.opens = 0; wifi->resetCounters();
        const QPointF pastT = c + QPointF(t25 + 2, 0);
        sendMouse(wifi, QEvent::MouseButtonPress, c, Qt::LeftButton, Qt::LeftButton);
        sendMouse(wifi, QEvent::MouseMove, pastT, Qt::NoButton, Qt::LeftButton);
        QVERIFY(!wifi->oemDragStarted);
        QVERIFY(!wifi->isDown());
        sendMouse(wifi, QEvent::MouseButtonRelease, pastT, Qt::LeftButton, Qt::NoButton);
        QTest::qWait(40);
        QCOMPARE(fakeCC.opens, 0);
        QVERIFY(!wifi->oemDragStarted);

        // 4. Right-click after cancelled drag still reaches OEM button
        wifi->resetCounters();
        sendMouse(wifi, QEvent::MouseButtonPress, c, Qt::RightButton, Qt::RightButton);
        sendMouse(wifi, QEvent::MouseButtonRelease, c, Qt::RightButton, Qt::NoButton);
        QCOMPARE(wifi->rightReleases, 1);

        // 5. Double-click sequence restarts tracking and clicks cleanly
        fakeCC.opens = 0; wifi->resetCounters();
        sendMouse(wifi, QEvent::MouseButtonPress, c, Qt::LeftButton, Qt::LeftButton);
        sendMouse(wifi, QEvent::MouseButtonRelease, c, Qt::LeftButton, Qt::NoButton);
        sendMouse(wifi, QEvent::MouseButtonDblClick, c, Qt::LeftButton, Qt::LeftButton);
        sendMouse(wifi, QEvent::MouseMove, c + QPointF(2, 1), Qt::NoButton, Qt::LeftButton);
        sendMouse(wifi, QEvent::MouseButtonRelease, c + QPointF(2, 1), Qt::LeftButton, Qt::NoButton);
        QTRY_COMPARE(fakeCC.opens, 2);
        QVERIFY(!wifi->oemDragStarted);
        QVERIFY(!wifi->isDown());

        // 6. Hide while pressed clears down state
        fakeCC.opens = 0;
        sendMouse(wifi, QEvent::MouseButtonPress, c, Qt::LeftButton, Qt::LeftButton);
        QVERIFY(wifi->isDown());
        wifi->hide();
        QVERIFY(!wifi->isDown());
        wifi->show();
        sendMouse(wifi, QEvent::MouseButtonRelease, c, Qt::LeftButton, Qt::NoButton);
        QTest::qWait(30);
        QCOMPARE(fakeCC.opens, 0);

        // 7. Non-system bar icon (both statusNotifierWidget and fixedWidget and panel2):
        // diagonal (7,7) has manhattan=14>=startDragDistance() but hypot~9.9 < T -> blocked!
        // movement past T hands off cleanly to OEM drag.
        for (StatusNotifierButton *btn : {normalMain, normalFixed, bar2Btn}) {
            btn->resetCounters();
            const qreal tb = TrayDrag::thresholdFor(btn->size());
            const QPointF bc = btn->rect().center();
            const int d = qMax(1, int(dragDist / 2)); // (d, d): manhattan ~ dragDist, hypot ~ 0.707*dragDist < T
            sendMouse(btn, QEvent::MouseButtonPress, bc, Qt::LeftButton, Qt::LeftButton);
            QCOMPARE(btn->pressCount, 1);
            sendMouse(btn, QEvent::MouseMove, bc + QPointF(d, d), Qt::NoButton, Qt::LeftButton);
            QVERIFY2(!btn->oemDragStarted, qPrintable("premature diagonal drag on " + btn->accessibleName()));
            sendMouse(btn, QEvent::MouseMove, bc + QPointF(tb + 2, 0), Qt::NoButton, Qt::LeftButton);
            QVERIFY2(btn->oemDragStarted, qPrintable("expected drag handoff on " + btn->accessibleName()));
            sendMouse(btn, QEvent::MouseButtonRelease, bc + QPointF(tb + 2, 0), Qt::LeftButton, Qt::NoButton);
        }

        // 8. System icon inside TrayOverflow popup (34x34 -> T=17):
        // sub-threshold jitter is consumed (never leaks to OEM stale origin);
        // past T starts TrayOverflow QDrag and clears isDown().
        QWidget *popup = nullptr;
        for (auto *w : QApplication::topLevelWidgets()) {
            if (w->objectName() == "liquidTrayOverflow" && hiddenSys->window() == w) popup = w;
        }
        if (!popup) {
            for (auto *w : QApplication::topLevelWidgets()) {
                if (w->objectName() == "liquidTrayOverflow" && w->isAncestorOf(hiddenSys)) popup = w;
            }
        }
        QVERIFY(popup != nullptr);
        sendMouse(arrow1, QEvent::MouseButtonPress, arrow1->rect().center(), Qt::LeftButton, Qt::LeftButton);
        QTRY_VERIFY(popup->isVisible());
        const qreal tp = TrayDrag::thresholdFor(hiddenSys->size());
        QVERIFY(tp >= 17.0);
        hiddenSys->resetCounters();
        fakeCC.opens = 0;
        const QPointF pc = hiddenSys->rect().center();
        sendMouse(hiddenSys, QEvent::MouseButtonPress, pc, Qt::LeftButton, Qt::LeftButton);
        sendMouse(hiddenSys, QEvent::MouseMove, pc + QPointF(1, 0), Qt::NoButton, Qt::LeftButton);
        sendMouse(hiddenSys, QEvent::MouseMove, pc + QPointF(9, 9), Qt::NoButton, Qt::LeftButton); // hypot ~12.7 < 17
        QVERIFY(!hiddenSys->oemDragStarted);
        QVERIFY(hiddenSys->isDown());
        bool popupDragSeen = false;
        QTimer::singleShot(25, hiddenSys, [&] {
            if (auto *drag = hiddenSys->findChild<QDrag *>()) {
                popupDragSeen = drag->mimeData()->hasFormat("application/x-ukui-liquid-tray-button");
            }
            QDrag::cancel();
        });
        sendMouse(hiddenSys, QEvent::MouseMove, pc + QPointF(tp + 2, 0), Qt::NoButton, Qt::LeftButton);
        QTest::qWait(80);
        QVERIFY(popupDragSeen);
        QVERIFY(!hiddenSys->oemDragStarted);
        QVERIFY(!hiddenSys->isDown());
        sendMouse(hiddenSys, QEvent::MouseButtonRelease, pc + QPointF(tp + 2, 0), Qt::LeftButton, Qt::NoButton);
        QTest::qWait(30);
        QCOMPARE(fakeCC.opens, 0);
    }
};

QTEST_MAIN(TrayQuotaTest)
#include "tray_quota_test.moc"
