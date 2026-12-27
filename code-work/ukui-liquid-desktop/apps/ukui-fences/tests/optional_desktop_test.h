#pragma once
#include "../src/WeatherClock.h"
#include "../src/ForecastCity.h"
#include <QMouseEvent>
#include "../src/DesktopWidgets.h"
#include <QPushButton>
#include "ResourceHub.h"
#include "../../ukui-metrics-topbar/src/StripFace.h"
#include <QNetworkAccessManager>

#include "../../ukui-metrics-topbar/tests/StripTextProbe.h"
static int optionalDesktopTest()
{
    const auto clock = ClockStyle::load();
    check(!clock.weather && !clock.digital, "existing clock defaults to analog with weather off");
    WeatherClock weather(nullptr);
    weather.configure(true, {false, true, "南京"});
    weather.configure(false, {true, true, "南京"});
    check(!weather.findChild<QNetworkAccessManager*>(), "hidden and analog clocks do not start networking");
    WeatherReading reading;
    const auto reply = R"({"current_condition":[{"temp_C":"18","lang_zh-cn":[{"value":"晴"}]}],"weather":[{"maxtempC":"22","mintempC":"12"}]})";
    check(WeatherClock::decode(reply,"南京",&reading) && reading.temp=="18" && reading.condition=="晴", "decode local weather fixture");
    check(!WeatherClock::decode("{}","南京",&reading), "missing observations stay unavailable");
    check(ForecastCity::find("杭州市").station=="58457" && ForecastCity::find("Hangzhou").station=="58457","localized name and pinyin select Hangzhou");
    check(ForecastCity::find("南京").station=="58238" && ForecastCity::find("虚构市").path.isEmpty(),"different cities resolve independently");
    check(ForecastCity::find("朝阳").ambiguous && ForecastCity::find("辽宁/朝阳").path=="ALN/chaoyang.html","ambiguous city requires its province");
    check(ForecastCity::stationFromPage("var stationid = \"58457\";")=="58457" && ForecastCity::forecastUrl("x/234").isEmpty(),"extract validated CMA station IDs only");
    const QByteArray details=R"({"current_condition":[{"temp_C":"15","FeelsLikeC":"13","humidity":"78","windspeedKmph":"9","winddir16Point":"NE"}],"weather":[{},{"mintempC":"7","maxtempC":"17"}]})";
    check(WeatherClock::decode(details,"杭州",&reading) && reading.humidity=="78" && reading.feels=="13" && reading.wind=="9" && reading.tomorrowLow=="7","one weather response contains all configurable rows");
    const auto options=StripOptions::load();
    check(!options.enabled && options.hideMaximized, "topbar is opt-in");
    check(clock.visibleDates(true)==ClockStyle::NoDates && clock.visibleDates(false)==ClockStyle::CivilOnly,"calendar-aware analog date");
    ClockStyle faceStyle{true,true,"杭州"};
    check(faceStyle.visibleDates(true)==ClockStyle::NoDates && faceStyle.visibleDates(false)==ClockStyle::BothDates,"calendar-aware digital date");
    faceStyle.dates=ClockStyle::CivilOnly;faceStyle.digits=ClockStyle::TwelveHour;
    check(faceStyle.save() && ClockStyle::load().digits==ClockStyle::TwelveHour && ClockStyle::load().visibleDates(true)==ClockStyle::CivilOnly,"independent style and date persistence");
    StripOptions all=options;all.channels=31;all.scale=120;all.fontFamily="Microsoft YaHei UI";
    StripFace face;
    StripTextProbe probe;
    {QPainter recorder(&probe);face.paint(recorder,all,StripFace::example());}
    const auto &ys=probe.engine.baselines;
    check(ys.size()>=12 && *std::max_element(ys.begin(),ys.end())-*std::min_element(ys.begin(),ys.end())<.51,
          "CPU, GPU, CJK labels, arrows and rates share one printed baseline");
    const QRect screen(-1600,0,1600,900);
    const QRect bar=StripFace::placement(options,screen);
    check(screen.contains(bar) && qAbs(bar.center().x()-screen.center().x())<2, "preview uses selected screen coordinates");

    auto *hub=ResourceHub::instance();
    QObject dock, topbar;
    auto status=[&]{return QJsonDocument::fromJson(hub->Status().toUtf8()).object();};
    hub->demand(&dock, ResourceHub::Network);
    QElapsedTimer waitRead;
    waitRead.start();
    while (status()["reads"].toObject()["network"].toInt() < 1 && waitRead.elapsed() < 500)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    auto first=status()["reads"].toObject()["network"].toInt();
    hub->demand(&topbar,ResourceHub::Network);
    QCoreApplication::processEvents();
    check(first==1 && status()["reads"].toObject()["network"].toInt()==first, "a second view shares the network read");
    hub->demand(&dock,0);
    check(status()["timer"].toBool() || status()["networkWaitingForLink"].toBool(), "other subscriber keeps live sampling or a kernel link watch");
    hub->demand(&topbar,0);
    check(!status()["timer"].toBool() && !status()["networkWaitingForLink"].toBool(), "last unsubscribe stops sampler and releases link watch");
    ClockStyle digital{true,true,"杭州"};
    QSettings settings;
    settings.setValue("desklets/clock/lastWeather",QVariantMap{{"city","杭州"},{"condition","Smoky haze"},
        {"temp","14"},{"low","6"},{"high","17"},{"feels","13"},{"humidity","78"},{"at",QDateTime::currentDateTimeUtc()}});
    settings.setValue("desklets/clock/digitalSize",QSize(374,199));
    settings.setValue("desklets/clock/face","analog");
    settings.setValue("desklets/clock/geometry",QRect(0,0,236,270));
    check(digital.save(),"save digital clock appearance");
    check(settings.value("desklets/clock/analogSize").toSize()==QSize(236,270)
        && settings.value("desklets/clock/geometry").toRect()==QRect(0,0,374,199),
        "switching faces before the clock is opened preserves both face sizes");
    const QRect stretched(0,0,400,201);
    settings.setValue("desklets/clock/geometry",stretched);
    DesktopCanvas desktop;desktop.show();desktop.setClockWidgetVisible(true);settle(180);
    auto *live=desktop.findChild<ClockDesklet *>();
    if(!live)return 1;
    const QRect geometry=live->geometry();
    check(geometry==stretched,"startup restores the stretched weather clock even with a stale digital face size");
    auto *provider=live->findChild<WeatherClock*>();
    if(!provider)return 1;
    QObject::disconnect(provider,&WeatherClock::forecastReady,live,nullptr);
    QList<QUrl> links;QObject::connect(provider,&WeatherClock::forecastReady,live,[&](const QUrl &url){links<<url;});
    auto click=[&](QEvent::Type type,QPoint where){
        QMouseEvent event(type,where,live->mapToGlobal(where),
            type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton,
            type==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(live,&event);
    };
    const auto hit=WeatherClock::weatherArea(QRectF(16,32,live->width()-32,live->height()-41)).center().toPoint();
    click(QEvent::MouseButtonPress,hit);click(QEvent::MouseButtonDblClick,QPoint(25,70));
    check(links.isEmpty(),"single click and double click on clock face do not navigate");
    click(QEvent::MouseButtonDblClick,hit);
    check(links==QList<QUrl>{QUrl("https://weather.cma.cn/web/weather/58457.html")} && !provider->findChild<QNetworkAccessManager*>(),"double-click uses Hangzhou station without another weather request");
    live->setEditMode(true);click(QEvent::MouseButtonDblClick,hit);live->setEditMode(false);check(links.size()==1,"layout editing does not open a browser");
    const auto proof=qEnvironmentVariable("LQUI_WIDGET_PROOF");
    if(!proof.isEmpty())live->grab().save(proof+"/weather.png");
    auto *timer=live->findChild<QPushButton *>("timerTab");
    const QRect tabs=timer->geometry();
    QElapsedTimer waitForMaterial;waitForMaterial.start();
    while(live->material().isNull() && waitForMaterial.elapsed()<3000)settle(20);
    check(!live->material().isNull(),"digital clock has a baked desktop backdrop");
    const auto clockHeader=live->grab().toImage();
    const auto preview=ClockDesklet::preview(&desktop,digital).toImage();
    const int sampleX=qRound(20*live->devicePixelRatioF()),sampleY=qRound(19*live->devicePixelRatioF());
    check(preview.pixel(sampleX,sampleY)==clockHeader.pixel(sampleX,sampleY),
          "clock preview shares the active desktop pill and wallpaper");
    const int builds=live->materialBuilds();
    timer->click();
    // Grab synchronously so an unrelated queued wallpaper refresh cannot
    // interleave with the state change being measured.
    check(live->grab().toImage().pixel(sampleX,sampleY)!=clockHeader.pixel(sampleX,sampleY) &&
          live->materialBuilds()==builds,"switching pills moves the highlight without rebuilding glass");
    settle();
    check(live->geometry()==geometry && timer->geometry()==tabs,"countdown keeps clock size, position and tab placement");
    check(live->tickInterval()==0,"ready countdown sleeps until user interaction");
    if(!proof.isEmpty())live->grab().save(proof+"/timer.png");
    live->findChild<QPushButton *>("clockTab")->click();
    check(live->geometry()==geometry && live->tickInterval()>0,"digital clock resumes in the same rectangle");
    const QSize analogSize(275,325);
    settings.setValue("desklets/clock/analogSize",analogSize);
    ClockStyle analog=digital;
    analog.digital=false;
    check(analog.save(),"switch to analog");
    live->reloadStyle();
    check(live->size()==analogSize,"switching faces recalls the analog dimensions");
    check(digital.save(),"switch back to digital");
    live->reloadStyle();
    check(live->geometry()==stretched,"switching back recalls the resized digital face");
    live->setEditMode(true);
    const QPoint grip=live->rect().bottomRight()-QPoint(4,4);
    const QPoint delta(37,23);
    click(QEvent::MouseButtonPress,grip);
    click(QEvent::MouseMove,grip+delta);
    click(QEvent::MouseButtonRelease,grip+delta);
    // Reopen before the save timer or destructor can run.
    const QRect dragged(stretched.topLeft(),stretched.size()+QSize(delta.x(),delta.y()));
    ClockDesklet reopened(&desktop);
    check(live->geometry()==dragged && reopened.geometry()==dragged,
        "releasing the resize grip persists the new rectangle for the next launch");
    return failures?1:0;
}
