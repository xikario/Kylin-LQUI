// The taskbar's casting watcher: a running casting app caps the session to
// lite; when it exits the cap is lifted. "sleep" stands in for ExceedShare.
#include "../CastingWatch.h"
#include <QCoreApplication>
#include <QProcess>
#include <QEventLoop>
#include <QFile>
#include <QElapsedTimer>
#include <functional>
#include <QTemporaryDir>
#include <cstdio>

static int failures=0;
#define CHECK(cond) do{if(!(cond)){std::fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#cond);++failures;}}while(0)

static bool awaitState(const std::function<bool()> &check,int ms=2400){
    QElapsedTimer elapsed;elapsed.start();
    while(!check() && elapsed.elapsed()<ms){
        QEventLoop loop;QTimer::singleShot(20,&loop,&QEventLoop::quit);loop.exec();
    }
    return check();
}
int main(int argc,char **argv){
    QTemporaryDir home,runtime;
    qputenv("XDG_CONFIG_HOME",home.path().toUtf8());qputenv("XDG_RUNTIME_DIR",runtime.path().toUtf8());
    QCoreApplication app(argc,argv);
    {QSettings s(LquiEffects::path(),QSettings::IniFormat);s.setValue("effects/castingApps",QStringList{"NoSuchCaster","sleep"});s.sync();}
    {
        LquiEffects::CastingWatch watch(&app);
        watch.scanNow();
        CHECK(!LquiEffects::casting());
        QProcess caster;caster.start("sleep",{"30"});caster.waitForStarted();
        watch.scanNow();
        CHECK(LquiEffects::casting()&&LquiEffects::castingApp()=="sleep");
        CHECK(LquiEffects::level()==LquiEffects::Level::Lite);
        caster.kill();caster.waitForFinished();
        watch.scanNow();
        CHECK(!LquiEffects::casting()&&LquiEffects::level()==LquiEffects::Level::Full);
        caster.start("sleep",{"30"});caster.waitForStarted();watch.scanNow();
        CHECK(LquiEffects::casting());
        watch.setWiredOutput("DP-2");
        CHECK(LquiEffects::castingApp()=="sleep");
        // Ending the wireless client must keep the wired cap.
        caster.kill();caster.waitForFinished();watch.scanNow();
        CHECK(LquiEffects::castingApp()=="DP-2" && LquiEffects::level()==LquiEffects::Level::Lite);
        watch.setWiredOutput({});
        CHECK(!LquiEffects::casting());
        caster.start("sleep",{"30"});caster.waitForStarted();watch.scanNow();
        // Leaving the destructor must not leave a stale cap behind.
        caster.kill();caster.waitForFinished();
    }
    LquiEffects::invalidate();
    CHECK(!LquiEffects::casting());
    const auto binary=home.path()+"/lqui-cast-test";
    CHECK(QFile::copy("/bin/sleep",binary));
    auto configure=[&](const QStringList &list){
        QSettings s(LquiEffects::path(),QSettings::IniFormat);s.setValue("effects/castingApps",list);s.sync();
    };
    configure({binary});
    {
        LquiEffects::CastingWatch watch(&app,15000);
        CHECK(!watch.polling());
        QProcess first,second;
        first.start(binary,{"60"});CHECK(first.waitForStarted());
        CHECK(awaitState([]{return LquiEffects::casting();}));
        second.start(binary,{"60"});CHECK(second.waitForStarted());
        first.kill();first.waitForFinished();CHECK(awaitState([&]{return LquiEffects::casting();}));
        second.kill();second.waitForFinished();
        CHECK(awaitState([]{return !LquiEffects::casting();}));
        CHECK(!watch.polling());
        CHECK(QFile::rename(binary,binary+".old"));CHECK(QFile::copy("/bin/sleep",binary));
        first.start(binary,{"60"});CHECK(first.waitForStarted());CHECK(awaitState([]{return LquiEffects::casting();}));
        first.kill();first.waitForFinished();CHECK(awaitState([]{return !LquiEffects::casting();}));
        // A configured comm without an executable path uses kernel events.
        configure({"lq-unknown-x"});
        {QEventLoop loop;QTimer::singleShot(1200,&loop,&QEventLoop::quit);loop.exec();}
        const bool genericEvents=!watch.polling();
        std::printf("custom comm detection: %s\n",genericEvents?"kernel events":"compatibility polling");
        const auto unknown=home.path()+"/lq-unknown-x";CHECK(QFile::copy("/bin/sleep",unknown));
        first.start(unknown,{"60"});CHECK(first.waitForStarted());
        CHECK(awaitState([]{return LquiEffects::casting();},genericEvents?2400:17000));
        first.kill();first.waitForFinished();CHECK(awaitState([]{return !LquiEffects::casting();},genericEvents?2400:17000));
        configure({});CHECK(awaitState([&]{return !watch.polling() && !LquiEffects::casting();}));
    }
    // Default list targets the MAXHUB client.
    {QSettings s(LquiEffects::path(),QSettings::IniFormat);s.remove("effects/castingApps");s.sync();}
    CHECK(LquiEffects::castingApps()==QStringList{"ExceedShare"});
    if(failures){std::fprintf(stderr,"%d failure(s)\n",failures);return 1;}
    std::puts("casting watch: ok");return 0;
}
