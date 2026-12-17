#include "DesktopSessionSettings.h"
#include <QDir>
#include <QLabel>
#include <QProcess>
#include <QPushButton>
#include <QVBoxLayout>

QWidget *createDesktopSessionSettings(DesktopCanvas *, QWidget *parent)
{
    auto *page = new QWidget(parent);
    page->setObjectName("desktopSessionSettings");
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *intro = new QLabel("按 Ctrl + Alt + Shift + P 打开独立恢复中心。可检查桌面、任务栏和开始菜单，只影响本次登录。", page);
    intro->setWordWrap(true);
    layout->addWidget(intro);
    auto *open = new QPushButton("打开恢复中心", page);
    open->setObjectName("desktopRecoveryCenter");
    layout->addWidget(open);
    QObject::connect(open, &QPushButton::clicked, page, [intro]{
        if (!QProcess::startDetached(QDir::homePath()+"/.local/bin/kylin-lqui-recovery", QStringList{}))
            intro->setText("未安装恢复中心，请更新会话组件。");
    });
    return page;
}
