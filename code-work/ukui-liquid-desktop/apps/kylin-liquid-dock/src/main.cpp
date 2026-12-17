#include "CrashTrace.h"
#include "DockWindow.h"
#include <QApplication>
#include <QIcon>

int main(int argc, char **argv)
{
    LquiCrashGuard::install("kylin-liquid-dock");
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("kylin-liquid-dock"));
    app.setApplicationDisplayName(QStringLiteral("麒麟液态任务栏"));
    app.setOrganizationName(QStringLiteral("kylin"));
    app.setQuitOnLastWindowClosed(false);
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("kylin-startmenu"), QIcon::fromTheme(QStringLiteral("ukui-panel"))));
    DockWindow dock;
    dock.show();
    return app.exec();
}
