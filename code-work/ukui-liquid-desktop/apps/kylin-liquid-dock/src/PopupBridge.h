#pragma once
#include <QObject>
#include <QRect>
#include <QString>

class PopupBridge final : public QObject {
    Q_OBJECT
public:
    explicit PopupBridge(QObject *parent = nullptr);
    bool toggleStartMenu();
    bool openStartMenu(int x, int y);
    bool toggleCalendar(const QRect &anchor);
    bool openControlCenter(const QRect &anchor, const QString &page = QStringLiteral("home"));
    bool toggleAiStation(const QRect &anchor);
    bool openAiPreferences(const QRect &anchor);
    bool captureAi(const QRect &anchor);

    static QString liquidStartService() { return QStringLiteral("org.ukui.LiquidLauncherContext"); }
    static QString startService() { return QStringLiteral("org.ukui.kaishicaidan.v2"); }
    static QString startPath() { return QStringLiteral("/ukuiKaishicaidanV2"); }
    static QString startInterface() { return QStringLiteral("org.ukui.kaishicaidan.v2"); }
    static QString calendarService() { return QStringLiteral("org.kylin.Lqui.Calendar"); }
    static QString controlService() { return QStringLiteral("org.kylin.Lqui.ControlCenter"); }
    static QString aiService() { return QStringLiteral("org.ukui.LiquidCli"); }
};
