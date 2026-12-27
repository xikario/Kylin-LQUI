#include "Drawer.h"
#include "BackgroundTask.h"
#include "FolderCli.h"
#include <cstring>
#include "SettingsBridge.h"
#include <QJsonObject>
#include <QApplication>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QCommandLineParser>
#include <QEventLoop>
#include <QTimer>
#include "StationDrop.h"
#include <cstdio>
#include <malloc.h>

int main(int argc,char **argv) {
    if (argc > 1 && (std::strcmp(argv[1], "--folder-harness") == 0 || std::strcmp(argv[1], "--folder-claude") == 0))
        return FolderCli::runAcp(argc, argv);
    // glibc raises its mmap threshold after a large block is freed, then keeps
    // later full-screen images (screenshots, glass tiles) in the heap for good.
    // A fixed threshold returns them to the system: about 66 -> 15 MiB measured.
    mallopt(M_MMAP_THRESHOLD,128*1024);mallopt(M_TRIM_THRESHOLD,128*1024);
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
    QApplication app(argc,argv);
    BackgroundTask::ApplicationScope backgroundScope;
    app.setQuitOnLastWindowClosed(false);app.setApplicationName("liquid-cli");app.setApplicationDisplayName("AI小站");app.setApplicationVersion("0.2.5");app.setDesktopFileName("liquid-cli");
    QCommandLineParser parser;parser.setApplicationDescription("AI小站 · Codex / Claude Code / DeepSeek Harness / Command Code / WorkBuddy Code");parser.addHelpOption();parser.addVersionOption();
    parser.addOption({"resident","登录时保持界面常驻，不展开、不连接模型"});
    parser.addOption({"show","展开并开始输入"});parser.addOption({"hide","收起"});parser.addOption({"toggle","展开或收起（适合绑定快捷键）"});
    parser.addOption({"settings","打开设置"});parser.addOption({"reload","重新读取设置"});parser.addOption({"quit","退出当前实例"});parser.addOption({"state","读取当前实例状态"});
    parser.addOption({"anchor","任务栏入口的逻辑坐标 x,y,w,h","rect"});
    parser.addOption({"drop","接收拖放内容","manifest"});
    parser.addOption({"drop-action","拖放后直接执行的快捷操作","action"});
    parser.addOption({"capture","打开 AI 小站的框选截图"});
    parser.addOption({"pet-chat","在入口上方打开宠物对话","character"});
    parser.process(app);
    const auto values=parser.value("anchor").split(',');QList<int> anchor;
    if(parser.isSet("anchor")) {
        if(values.size()!=4)return 2;
        for(const auto &v:values){bool ok=false;const int n=v.toInt(&ok);if(!ok)return 2;anchor.append(n);}
    }
    const QString service="org.ukui.LiquidCli";auto bus=QDBusConnection::sessionBus();
    auto remote=[&](const QString &method,const QList<QVariant> &arguments=QList<QVariant>{}){
        auto request=QDBusMessage::createMethodCall(service,"/Cli",service,method);request.setArguments(arguments);request.setAutoStartService(false);
        return bus.call(request,QDBus::Block,1200);
    };
    // Read-only/control invocations must never temporarily own the service name:
    // --state racing a cold launch used to make the real UI instance exit.
    if(parser.isSet("state")||parser.isSet("quit")||parser.isSet("hide")||parser.isSet("reload")){
        const auto reply=remote(parser.isSet("state")?"State":parser.isSet("quit")?"Quit":parser.isSet("reload")?"Reload":"Hide");
        if(reply.type()==QDBusMessage::ErrorMessage){
            if(!parser.isSet("state") && (reply.errorName()=="org.freedesktop.DBus.Error.ServiceUnknown" || reply.errorName()=="org.freedesktop.DBus.Error.NameHasNoOwner"))return 0;
            return 1;
        }
        if(parser.isSet("state")&&!reply.arguments().isEmpty())std::puts(reply.arguments().first().toString().toUtf8().constData());
        return 0;
    }
    if(!bus.registerService(service)) {
        if(parser.isSet("pet-chat")) {
            if(anchor.size()!=4)return 2;
            return remote("PetChatAt",{parser.value("pet-chat"),anchor[0],anchor[1],anchor[2],anchor[3]}).type()==QDBusMessage::ErrorMessage?1:0;
        }
        if(parser.isSet("resident"))return 0;
        if(parser.isSet("drop")||parser.isSet("capture")) {
            const auto a=anchor.size()==4?anchor:QList<int>{0,0,0,0};
            const bool drop=parser.isSet("drop");
            for(int attempt=0;attempt<30;++attempt) {
                const auto reply=drop?(parser.isSet("drop-action")?remote("ImportDropActionAt",{parser.value("drop"),parser.value("drop-action"),a[0],a[1],a[2],a[3]}):remote("ImportDropAt",{parser.value("drop"),a[0],a[1],a[2],a[3]}))
                                     :remote("CaptureAt",{a[0],a[1],a[2],a[3]});
                if(reply.type()!=QDBusMessage::ErrorMessage)return !drop||!StationDrop::owns(parser.value("drop"))?0:1;
                if(reply.errorName()!="org.freedesktop.DBus.Error.UnknownObject")return 1;
                QEventLoop settle;QTimer::singleShot(100,&settle,&QEventLoop::quit);settle.exec();
            }
            return 1;
        }
        const auto reply=anchor.size()==4
            ?remote(parser.isSet("settings")?"PreferencesAt":parser.isSet("show")?"ShowAt":"ToggleAt",{anchor[0],anchor[1],anchor[2],anchor[3]})
            :remote(parser.isSet("settings")?"Preferences":parser.isSet("toggle")?"Toggle":"Show");
        return reply.type()!=QDBusMessage::ErrorMessage?0:1;
    }
    Drawer drawer(Settings::load());
    auto *settingsBridge=new LquiSettings::Bridge("ai",[&drawer](const QString &){return drawer.settingsBridgeRoot();},[]{return QJsonArray{QJsonObject{{"id","general"},{"title","任务栏 AI 助手"},{"group","AI"}}};},&drawer);settingsBridge->registerOnSession();
    bus.registerObject("/Cli",&drawer,QDBusConnection::ExportScriptableSlots|QDBusConnection::ExportScriptableSignals);
    if(parser.isSet("drop")){const auto a=anchor.size()==4?anchor:QList<int>{0,0,0,0};const bool ok=parser.isSet("drop-action")?drawer.ImportDropActionAt(parser.value("drop"),parser.value("drop-action"),a[0],a[1],a[2],a[3]):drawer.ImportDropAt(parser.value("drop"),a[0],a[1],a[2],a[3]);if(!ok)return 1;}
    else if(parser.isSet("pet-chat")&&anchor.size()==4)drawer.PetChatAt(parser.value("pet-chat"),anchor[0],anchor[1],anchor[2],anchor[3]);
    else if(parser.isSet("capture")){const auto a=anchor.size()==4?anchor:QList<int>{0,0,0,0};drawer.CaptureAt(a[0],a[1],a[2],a[3]);}
    else if(anchor.size()==4){if(parser.isSet("settings"))drawer.PreferencesAt(anchor[0],anchor[1],anchor[2],anchor[3]);else if(parser.isSet("show"))drawer.ShowAt(anchor[0],anchor[1],anchor[2],anchor[3]);else drawer.ToggleAt(anchor[0],anchor[1],anchor[2],anchor[3]);}
    else if(parser.isSet("settings"))drawer.Preferences();else if(parser.isSet("show")||parser.isSet("toggle"))drawer.Show();
    return app.exec();
}
