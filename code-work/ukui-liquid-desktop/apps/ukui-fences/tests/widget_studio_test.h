#pragma once
// Runs on a private X server and session bus. Use local calendar and music data.
static int runWidgetStudio(const QString &root,const QString &output,const QString &wall)
{
    QSettings s;
    s.setValue("systemMonitor/autoStart",false);
    s.setValue("systemMonitor/compact",true);
    s.setValue("desklets/clock/face","digital");
    s.setValue("desklets/calendar/agendaCollapsed",true);
    s.setValue("appearance/reduceMotion",true);
    s.sync();
    QDir().mkpath(output);
    QDir().mkpath(root+"/config/kyfences");
    QFile layout(root+"/config/kyfences/layout.json");
    if(!layout.open(QIODevice::WriteOnly))return 2;
    layout.write(QJsonDocument(QJsonObject{{"wallpaperPath",wall},{"wallpaperMode",2},{"fences",QJsonArray{}}}).toJson());
    layout.close();
    DesktopCanvas canvas;
    canvas.showAndActivate();
    canvas.setCalendarWidgetVisible(true);
    canvas.setClockWidgetVisible(true);
    canvas.setMusicWidgetVisible(true);
    canvas.showSystemMonitorWidget();
    auto *cal=canvas.findChild<CalendarDesklet *>();
    auto *clock=canvas.findChild<ClockDesklet *>();
    auto *music=canvas.findChild<MusicDesklet *>();
    auto *monitor=canvas.findChild<SystemMonitor *>();
    if(!cal || !clock || !music || !monitor)return 2;
    cal->move(140,135);clock->setGeometry(556,135,360,144);music->move(556,285);
    monitor->move(168,485);
    QCursor::setPos(20,20);
    settle(1450);
    const QRect sample(122,113,812,642);
    const auto capture=[&](const QString &name){
        const auto image=canvas.grab(sample).toImage();
        check(image.save(output+"/"+name+".png"),"save native widget sample");
    };
    for(auto *widget:QList<QWidget *>{cal,clock,music,monitor}){
        qInfo()<<widget->metaObject()->className()<<widget->geometry();
        check(widget->isVisible() && sample.contains(widget->geometry()),"widget is inside the sample");
    }
    for (auto *widget:QList<LiquidDesklet *>{cal,clock,music}) {
        check(!widget->material().isNull(),"native desklet material ready");
        for(auto *button:widget->findChildren<QPushButton *>())
            if(button->isVisible() && button->parentWidget()==widget)
                check(widget->rect().contains(button->geometry()),"visible button remains inside its card");
    }
    capture("idle");
    auto bus=QDBusConnection::sessionBus();
    MusicFixture fixture;
    fixture.song="沿海公路";fixture.pos=73000000;
    QImage photo(wall);
    if(!photo.isNull()){
        photo.scaledToHeight(300,Qt::SmoothTransformation).save(root+"/cover.png");
        fixture.art=QUrl::fromLocalFile(root+"/cover.png").toString();
    }
    const QString service="org.mpris.MediaPlayer2.strawberry",path="/org/mpris/MediaPlayer2";
    if(!bus.registerObject(path,&fixture,QDBusConnection::ExportAllSlots|QDBusConnection::ExportAllProperties)
        || !bus.registerService(service))return 2;
    settle(550);
    check(music->player()->connected(),"local album available");
    const auto builds=music->materialBuilds();
    capture("album");
    check(builds==music->materialBuilds(),"painting the album reuses its material");
    bus.unregisterService(service);bus.unregisterObject(path);
    return failures ? 1 : 0;
}
