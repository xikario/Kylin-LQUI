#include "EwmhWindowFilter.h"
#include <QCoreApplication>
#include <cstdio>

static int g_fails = 0;

static void check(bool cond, const char *label)
{
    if (cond) {
        std::printf("PASS %s\n", label);
        return;
    }
    std::fprintf(stderr, "FAIL %s\n", label);
    ++g_fails;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    EwmhWindowState visible;
    check(ewmhShowsOnTaskbar(EwmhWindowType::Normal, visible), "normal window listed");
    check(!ewmhShowsOnTaskbar(EwmhWindowType::Dialog, visible), "dialog filtered");
    check(!ewmhShowsOnTaskbar(EwmhWindowType::Utility, visible), "utility filtered");
    check(!ewmhShowsOnTaskbar(EwmhWindowType::Toolbar, visible), "toolbar filtered");
    check(!ewmhShowsOnTaskbar(EwmhWindowType::Menu, visible), "menu filtered");

    EwmhWindowState skip;
    skip.skipTaskbar = true;
    check(!ewmhShowsOnTaskbar(EwmhWindowType::Normal, skip), "SKIP_TASKBAR filtered");
    check(!ewmhShowsOnTaskbar(EwmhWindowType::Dock, visible), "DOCK filtered");
    check(!ewmhShowsOnTaskbar(EwmhWindowType::Desktop, visible), "DESKTOP filtered");
    check(!ewmhShowsOnTaskbar(EwmhWindowType::Splash, visible), "SPLASH filtered");
    check(!ewmhShowsOnTaskbar(EwmhWindowType::Notification, visible), "NOTIFICATION filtered");

    QVector<EwmhWindowInfo> windows;
    EwmhWindowInfo a;
    a.id = 10;
    a.title = QStringLiteral("Terminal");
    a.wmClass = QStringLiteral("konsole");
    a.type = EwmhWindowType::Normal;
    a.active = true;
    windows.append(a);
    EwmhWindowInfo b = a;
    b.id = 11;
    b.active = false;
    windows.append(b);
    EwmhWindowInfo dock;
    dock.id = 99;
    dock.title = QStringLiteral("Dock");
    dock.wmClass = QStringLiteral("kylin-liquid-dock");
    dock.type = EwmhWindowType::Dock;
    windows.append(dock);
    EwmhWindowInfo skipWin;
    skipWin.id = 50;
    skipWin.title = QStringLiteral("Hidden helper");
    skipWin.wmClass = QStringLiteral("helper");
    skipWin.state.skipTaskbar = true;
    windows.append(skipWin);
    EwmhWindowInfo editor;
    editor.id = 20;
    editor.title = QStringLiteral("Notes");
    editor.wmClass = QStringLiteral("pluma");
    windows.append(editor);

    const auto groups = ewmhGroupWindows(windows);
    check(groups.size() == 2, "dock and skip-taskbar excluded from groups");
    check(groups[0].id == QLatin1String("konsole") && groups[0].windows.size() == 2, "class grouping");
    check(groups[0].active, "active window marks group");
    check(groups[1].id == QLatin1String("pluma"), "second group is editor");

    check(ewmhTaskClickAction(true) == EwmhClickAction::Minimize, "focused group minimizes");
    check(ewmhTaskClickAction(false) == EwmhClickAction::Activate, "background group activates");

    EwmhWindowInfo urgent;
    urgent.id = 77;
    urgent.wmClass = QStringLiteral("mail");
    urgent.state.demandsAttention = true;
    const auto urgentGroups = ewmhGroupWindows({urgent});
    check(urgentGroups.size() == 1 && urgentGroups[0].urgent, "DEMANDS_ATTENTION marks the group");

    check(!ewmhHasUrgencyHint(0), "empty WM_HINTS is not urgent");
    check(!ewmhHasUrgencyHint(1u | 2u | 4u | 32u | 64u), "ordinary WM_HINTS bits are not XUrgencyHint");
    check(ewmhHasUrgencyHint(kEwmhXUrgencyHint), "XUrgencyHint is bit 8");
    EwmhWindowInfo hintsOnly;
    hintsOnly.id = 88;
    hintsOnly.wmClass = QStringLiteral("mail");
    hintsOnly.wmHintsFlags = 1u | 2u | 64u;
    check(!ewmhDemandsAttention(hintsOnly), "WM_HINTS without bit 8 is not urgent");
    hintsOnly.wmHintsFlags = kEwmhXUrgencyHint;
    check(ewmhDemandsAttention(hintsOnly), "WM_HINTS XUrgencyHint is urgent");

    EwmhWindowInfo aiBall;
    aiBall.id = 3;
    aiBall.wmClass = QStringLiteral("liquid-cli");
    aiBall.type = EwmhWindowType::Utility;
    aiBall.transientFor = 9;
    check(!ewmhShowsOnTaskbar(aiBall, 1, EwmhWindowType::Other, true), "liquid-cli utility ball stays off the taskbar");
    check(!ewmhClassShowsOnTaskbar(QStringLiteral("liquid-cli"), QStringLiteral("liquid-cli")),
          "liquid-cli class filtered");
    check(ewmhTransientShowsOnTaskbar(9, 3, 1, EwmhWindowType::Normal, true) == false,
          "TRANSIENT_FOR a normal window is filtered");

    const auto ayatana = parseStatusNotifierAddress(
        QStringLiteral(":1.1523/org/ayatana/NotificationItem/tray_icon_tray_app_cc_switch"));
    check(ayatana.service == QLatin1String(":1.1523")
              && ayatana.path == QLatin1String("/org/ayatana/NotificationItem/tray_icon_tray_app_cc_switch"),
          "SNI :1.n/org/ayatana path split");

    const auto names = ewmhParseWmClass(QByteArray("pluma\0Pluma\0", 13));
    check(names.size() == 2 && names[0] == QLatin1String("pluma") && names[1] == QLatin1String("Pluma"),
          "WM_CLASS instance/class split");
    check(ewmhParseUtf8Name(QByteArray("终端")) == QString::fromUtf8("终端"), "UTF-8 _NET_WM_NAME");

    const auto sni = parseStatusNotifierAddress(QStringLiteral("org.kde.StatusNotifierItem-1200-1"));
    check(sni.service == QLatin1String("org.kde.StatusNotifierItem-1200-1")
              && sni.path == QLatin1String("/StatusNotifierItem"),
          "SNI default path");
    const auto sniPath = parseStatusNotifierAddress(QStringLiteral("org.foo.bar/org/ayatana/NotificationItem"));
    check(sniPath.service == QLatin1String("org.foo.bar")
              && sniPath.path == QLatin1String("/org/ayatana/NotificationItem"),
          "SNI service/path split");

    if (g_fails != 0) {
        std::fprintf(stderr, "%d EWMH assertions failed\n", g_fails);
        return 1;
    }
    std::printf("ALL PASS EwmhWindowTracker filters and grouping\n");
    return 0;
}
