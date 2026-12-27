#include "StartIconPreference.h"
#include "StartQilin.h"
#include "TaskbarPetLayout.h"
#include "StartQilinScenes.h"
#include "PanelAiStation.h"
#include "StationMetrics.h"
#include "ClaudeQuota.h"
#include <QtTest>
#include <QApplication>
#include <QAbstractButton>
#include <QDBusConnection>
#include <QDir>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QLabel>
#include <QProcess>
#include <QTcpServer>
#include <QTcpSocket>
#include <QPushButton>
#include <QScreen>
#include <QTemporaryDir>
#include <QContextMenuEvent>
#include <QMenu>
#include <QLibrary>
#include <memory>
#include <QPainter>
#include <QElapsedTimer>
#include <QDragEnterEvent>
#include <QDropEvent>
#include "StationDrop.h"
#include "PetEntry.h"
#include <X11/Xlib.h>
#undef Bool

class UKUIPanel:public QWidget { Q_OBJECT public:using QWidget::QWidget; };
class LunarCalendarWidget:public QWidget { Q_OBJECT public:using QWidget::QWidget; };
class FakeCalendar:public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface","org.kylin.Lqui.Calendar")
public:int calls=0;QRect anchor;
public slots:
    Q_SCRIPTABLE void Toggle(int x,int y,int w,int h){++calls;anchor=QRect(x,y,w,h);}
};
class FakePet:public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface","org.ukui.AiPet")
public: int toggles=0;
public slots:
    Q_SCRIPTABLE void Toggle(){++toggles;}
};
class FakeStation:public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface","org.ukui.LiquidCli")
public:QString chatPet;int petOpens=0;int shownAt=0;int calls=0,preferences=0,drops=0,captures=0,actionDrops=0;QRect anchor,settingsAnchor,dropAnchor,captureAnchor;QJsonObject payload;QString action;bool capturePopup=false;
public slots:
    Q_SCRIPTABLE void PetChatAt(const QString &id,int x,int y,int w,int h){++petOpens;chatPet=id;anchor=QRect(x,y,w,h);}
    Q_SCRIPTABLE void ShowAt(int x,int y,int w,int h){++shownAt;anchor=QRect(x,y,w,h);}
    Q_SCRIPTABLE void ToggleAt(int x,int y,int w,int h){++calls;anchor=QRect(x,y,w,h);}
    Q_SCRIPTABLE void PreferencesAt(int x,int y,int w,int h){++preferences;settingsAnchor=QRect(x,y,w,h);}
    Q_SCRIPTABLE void CaptureAt(int x,int y,int w,int h){++captures;captureAnchor=QRect(x,y,w,h);capturePopup=QApplication::activePopupWidget()!=nullptr;}
    Q_SCRIPTABLE bool ImportDropActionAt(const QString &manifest,const QString &name,int x,int y,int w,int h){payload=StationDrop::read(manifest);action=name;dropAnchor=QRect(x,y,w,h);++actionDrops;StationDrop::discard(manifest);return !payload.isEmpty();}
    Q_SCRIPTABLE bool ImportDropAt(const QString &manifest,int x,int y,int w,int h){payload=StationDrop::read(manifest);dropAnchor=QRect(x,y,w,h);++drops;StationDrop::discard(manifest);return !payload.isEmpty();}
};
// Keep all start-button mode changes out of the user's launcher settings.
class StartSettingsFixture {
    QTemporaryDir dir;
    QByteArray previous=qgetenv("XDG_CONFIG_HOME");
public:
    StartSettingsFixture(){ qputenv("XDG_CONFIG_HOME",dir.path().toUtf8()); }
    ~StartSettingsFixture(){
        if(previous.isNull())qunsetenv("XDG_CONFIG_HOME");else qputenv("XDG_CONFIG_HOME",previous);
    }
    void setPet(bool value){
        QSettings settings(StartIconPreference::path(),QSettings::IniFormat);
        StartIconPreference::save(settings,value);
    }
};
class StationTest:public QObject {
    Q_OBJECT
    // Each scale runs in its own process; never count another test's staged
    // drops or touch the desktop user's live AI station cache.
    QTemporaryDir cacheHome;
    static void write(const QString &path,const QByteArray &data){QDir().mkpath(QFileInfo(path).path());QFile f(path);QVERIFY(f.open(QIODevice::WriteOnly));f.write(data);}
private slots:
    void claudeQuotaWindows() {
        QCOMPARE(ClaudeQuota::windowKind("5h"),5);QCOMPARE(ClaudeQuota::windowKind("7d"),7);
        QCOMPARE(ClaudeQuota::windowKind("7 天"),7);QCOMPARE(ClaudeQuota::windowKind("opus 4.5 7d"),7);
        QCOMPARE(ClaudeQuota::windowKind("15m"),0);QCOMPARE(ClaudeQuota::windowKind("monthly"),0);
        const auto window=[](const char *name,int used){return QJsonObject{{"name",name},{"used",used},{"remaining",100-used}};};
        const auto json=[](const QJsonArray &windows){return QJsonDocument(QJsonObject{{"data",QJsonArray{
            QJsonObject{{"provider","other"},{"windows",QJsonArray{QJsonObject{{"name","5h"},{"used",99}}}}},
            QJsonObject{{"provider","claude"},{"windows",windows}}}}}).toJson();};
        // A model-specific window never replaces the plain one, in any order.
        for(const auto &windows:{QJsonArray{window("5h",20),window("7d",30),window("7d opus",90)},
                                 QJsonArray{window("7d opus",90),window("7d",30),window("5h",20)}}) {
            const auto q=ClaudeQuota::parse(json(windows));
            QVERIFY(q.valid);QCOMPARE(q.rem5h,80);QCOMPARE(q.rem7d,70);
        }
        QVERIFY(!ClaudeQuota::parse("not json").valid);QVERIFY(!ClaudeQuota::parse(json({})).valid);
    }
    void initTestCase(){
        QVERIFY(cacheHome.isValid());
        QVERIFY(qputenv("XDG_CACHE_HOME",cacheHome.path().toUtf8()));
        QCOMPARE(StationDrop::root(),cacheHome.path()+"/ai-station/drops");
    }
    void clockUsesIndependentCalendarWithoutNativeActivation(){
        auto bus=QDBusConnection::sessionBus();FakeCalendar service;
        QVERIFY(bus.registerService("org.kylin.Lqui.Calendar"));
        QVERIFY(bus.registerObject("/Calendar",&service,QDBusConnection::ExportAllSlots));
        UKUIPanel panel;panel.resize(660,48);auto *row=new QHBoxLayout(&panel);
        auto *wrapper=new QWidget(&panel);wrapper->setObjectName("ukui-panel_plugin_QFrame_calendar");
        auto *layout=new QHBoxLayout(wrapper);auto *calendar=new QWidget(wrapper);auto *inside=new QHBoxLayout(calendar);
        auto *button=new QPushButton("clock",calendar);inside->addWidget(button);layout->addWidget(calendar);row->addWidget(wrapper);
        int nativeCalls=0;connect(button,&QPushButton::clicked,[&]{++nativeCalls;});
        panel.show();PanelAiStation bridge(&panel);
        QTRY_VERIFY(button->property("stationMinimalClock").toBool());
        QTest::mouseClick(button,Qt::LeftButton);QTRY_COMPARE(service.calls,1);QCOMPARE(nativeCalls,0);
        QVERIFY(service.anchor.width()>0);QTest::qWait(270);
        QTest::keyClick(button,Qt::Key_Space);QTRY_COMPARE(service.calls,2);QCOMPARE(nativeCalls,0);
        QVERIFY(bridge.OpenCalendar());QTRY_COMPARE(service.calls,3);
        bus.unregisterObject("/Calendar");bus.unregisterService("org.kylin.Lqui.Calendar");
    }
    void calendarIgnoresLateOemRepositionWithoutDpiOscillation(){
        const auto screen=QGuiApplication::primaryScreen()->availableGeometry();
        UKUIPanel panel;panel.setGeometry(screen.left()+100,screen.bottom()-60,650,48);panel.show();PanelAiStation bridge(&panel);
        LunarCalendarWidget calendar;calendar.resize(300,400);calendar.move(900,200);calendar.show();
        QTest::qWait(250);QPoint expected(panel.geometry().right()-calendar.width()+1,panel.y()-calendar.height()-8);
        QVERIFY((calendar.pos()-expected).manhattanLength()<=2);QVERIFY(calendar.windowOpacity()>.99);
        for(int n=0;n<4;++n){calendar.move(950,200+n*10);QVERIFY((calendar.pos()-expected).manhattanLength()<=2);QTest::qWait(30);QVERIFY((calendar.pos()-expected).manhattanLength()<=2);}
        calendar.move(expected+QPoint(1,0));const auto rounded=calendar.pos();QTest::qWait(100);QCOMPARE(calendar.pos(),rounded);
        calendar.resize(330,430);QTest::qWait(80);expected=QPoint(panel.geometry().right()-calendar.width()+1,panel.y()-calendar.height()-8);QVERIFY((calendar.pos()-expected).manhattanLength()<=2);
        calendar.hide();calendar.move(950,200);calendar.show();QTest::qWait(220);QVERIFY((calendar.pos()-expected).manhattanLength()<=2);QVERIFY(calendar.windowOpacity()>.99);
    }
    void networkAccounting(){
        QTemporaryDir root;StationMetrics metrics(root.path()+"/sys",root.path()+"/proc");
        for(const QString &name:QStringList{"eth0","tun0","lo"}) {
            write(root.path()+"/sys/class/net/"+name+"/operstate","up");
            if(name=="eth0")QDir().mkpath(root.path()+"/sys/class/net/"+name+"/device");
        }
        write(root.path()+"/proc/net/dev","eth0: 1000 0 0 0 0 0 0 0 2000 0 0 0 0 0 0 0\ntun0: 9000 0 0 0 0 0 0 0 9000 0 0 0 0 0 0 0\nlo: 99999 0 0 0 0 0 0 0 9999 0 0 0 0 0 0 0\n");
        const auto n=metrics.network();QCOMPARE(n.keys(),QStringList{"eth0"});
        QVERIFY(!metrics.updateNetwork(n,0).valid);
        auto rates=metrics.updateNetwork({{"eth0",{3000,6000}}},2000);QVERIFY(rates.valid);QCOMPARE(rates.down,1000.);QCOMPARE(rates.up,2000.);
        QVERIFY(!metrics.updateNetwork({{"eth0",{10,20}}},4000).valid); // reset is not a huge spike
        QVERIFY(!metrics.updateNetwork({{"eth1",{9999,9999}}},6000).valid); // hotplug establishes its own baseline
        QVERIFY(!metrics.updateNetwork({},8000).valid);
        QCOMPARE(StationMetrics::rate(0),QString("0 B/s"));QCOMPARE(StationMetrics::rate(2048),QString("2.0 KB/s"));
    }
    void sensorIdentityAndPeak(){
        QTemporaryDir root;StationMetrics metrics(root.path(),"/nonexistent");
        write(root.path()+"/class/hwmon/hwmon0/name","acpitz");write(root.path()+"/class/hwmon/hwmon0/temp1_input","55000");
        write(root.path()+"/class/hwmon/hwmon1/name","nvme");write(root.path()+"/class/hwmon/hwmon1/temp1_input","95000");
        auto t=metrics.temperature(0);QCOMPARE(t.current,55.);QCOMPARE(t.label,QString("机温"));
        write(root.path()+"/class/hwmon/hwmon0/temp1_input","45000");t=metrics.temperature(10000);QCOMPARE(t.current,45.);QCOMPARE(t.peak,55.);
        t=metrics.temperature(310001);QCOMPARE(t.peak,45.);
        write(root.path()+"/class/hwmon/hwmon2/name","coretemp");write(root.path()+"/class/hwmon/hwmon2/temp1_input","65000");
        t=metrics.temperature(320000);QCOMPARE(t.current,65.);QCOMPARE(t.label,QString("均温"));
        write(root.path()+"/class/hwmon/hwmon2/temp1_input","200000");
        t=metrics.temperature(330000);QCOMPARE(t.current,45.);QCOMPARE(t.label,QString("机温"));QCOMPARE(t.peak,45.);
        QFile::remove(root.path()+"/class/hwmon/hwmon0/temp1_input");QVERIFY(metrics.temperature(340000).current<0);
    }
    void qilinInteractsWithRainAndBall(){
        StartQilin art;
        auto propBounds=[&](StartQilin::Move move,qreal t){
            const auto image=art.render(move,t).toImage().scaled(48,48,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
            QRect bounds;
            for(int y=0;y<image.height();++y)for(int x=0;x<image.width();++x){
                const QColor c=image.pixelColor(x,y);
                if(c.alpha()<170||c.red()<215)continue;
                const bool canopy=c.green()>156&&c.green()<228&&c.blue()<147;
                const bool redStripe=c.green()>55&&c.green()<137&&qAbs(c.green()-c.blue())<27;
                if(move==StartQilin::Rain?canopy:redStripe)bounds|=QRect(x,y,1,1);
            }
            return bounds;
        };
        const auto canopy=propBounds(StartQilin::Rain,.55);
        QVERIFY(canopy.width()>=15);
        QVERIFY(propBounds(StartQilin::Rain,.12).width()<canopy.width()/2);
        const auto nose=propBounds(StartQilin::Ball,.37);
        const auto bounce=propBounds(StartQilin::Ball,.74);
        QVERIFY(nose.width()>=3&&bounce.width()>=3);
        QVERIFY(bounce.center().x()-nose.center().x()>8);
        QVERIFY(bounce.center().y()-nose.center().y()>15);
    }
    void qilinAirborneFrames(){
        StartQilin art;
        const auto tile=art.render(StartQilin::Rest,0).width();
        for(const auto move:{StartQilin::Flip,StartQilin::DoubleBounce,StartQilin::Kickflip}){
            int above=0,highest=0;const int frames=StartQilin::timing(move).frames;
            for(int f=0;f<frames;++f){
                const qreal t=(f+1.)/(frames+1.),lift=StartQilinScenes::flightLift(move,t);
                const auto image=art.render(move,t,lift).toImage();
                QCOMPARE(image.width(),tile);QCOMPARE(image.height(),lift>0?2*tile:tile);
                int first=image.height();
                for(int y=0;y<image.height();++y)for(int x=0;x<tile;++x){
                    if(qAlpha(image.pixel(x,y))<12)continue;
                    first=qMin(first,y);
                    QVERIFY(x>0&&x<tile-1&&y>0&&y<image.height()-1);
                }
                if(lift>0&&first<tile){++above;highest=qMax(highest,tile-first);}
            }
            QVERIFY(above>=frames/4);QVERIFY(highest>=tile/3);
            QCOMPARE(StartQilinScenes::flightLift(move,1),0.);
        }
    }
    void qilinFlightIsInputTransparent(){
        if(QGuiApplication::platformName()!="xcb")QSKIP("X11 input shape");
        std::unique_ptr<Display,decltype(&XCloseDisplay)> display(XOpenDisplay(nullptr),XCloseDisplay);
        QVERIFY(display);auto *d=display.get();
        const QByteArray name="_NET_WM_CM_S"+QByteArray::number(DefaultScreen(d));
        const Atom atom=XInternAtom(d,name.constData(),False);
        const bool composited=XGetSelectionOwner(d,atom)!=0;
        StartSettingsFixture config;config.setPet(true);
        UKUIPanel panel;panel.setGeometry(250,250,180,48);
        QPushButton button(&panel);button.setObjectName("StartMenuButton");button.setFixedSize(44,44);
        panel.show();PanelAiStation adapter(&panel);
        QTRY_VERIFY(button.findChild<QTimer*>("qilinGestureFrame"));
        auto *timer=button.findChild<QTimer*>("qilinGestureFrame");
        auto *idle=button.findChild<QTimer*>("qilinIdleWait");
        const auto flip=StartQilin::timing(StartQilin::Flip);
        QEvent leave(QEvent::Leave);
        for(int i=1;i<StartQilin::Count;++i){
            QEvent enter(QEvent::Enter);QApplication::sendEvent(&button,&enter);
            if(timer->interval()==flip.ms)break;
            QApplication::sendEvent(&button,&leave);
        }
        QCOMPARE(timer->interval(),flip.ms);
        Window before=0,after=0;int revert=0;XGetInputFocus(d,&before,&revert);
        for(int i=0;i<flip.frames/2;++i)QMetaObject::invokeMethod(timer,"timeout");
        QApplication::sendEvent(&button,&leave);QVERIFY(timer->isActive()); // Land even if the cursor moves away.
        QGuiApplication::sync();
        QWidget *wing=nullptr;
        for(auto *w:QApplication::topLevelWidgets())if(w->objectName()=="qilinFlightWindow")wing=w;
        if(composited){
            QVERIFY(wing && wing->isVisible());
            QVERIFY(wing->geometry().bottom()<button.mapToGlobal(QPoint()).y());
            QLibrary ext("Xext",6);
            using ShapeRects=XRectangle*(*)(Display*,Window,int,int*,int*);
            auto rects=reinterpret_cast<ShapeRects>(ext.resolve("XShapeGetRectangles"));QVERIFY(rects);
            int count=-1,order=0;
            auto *result=rects(d,wing->winId(),2,&count,&order);if(result)XFree(result);
            QCOMPARE(count,0); // Empty native ShapeInput lets other apps receive the click.
            XGetInputFocus(d,&after,&revert);QCOMPARE(after,before);
        }else QVERIFY(!wing||!wing->isVisible());
        for(int i=flip.frames/2;i<flip.frames;++i)QMetaObject::invokeMethod(timer,"timeout");
        QVERIFY(!wing||!wing->isVisible());QVERIFY(!timer->isActive());QVERIFY(idle->isActive());
    }
    void qilinPerchSharesPortraitCurve(){
        StartQilin art;
        const auto idle=art.render(StartQilin::Rest,0).toImage();
        const int side=idle.width();
        const qreal scale=side/TaskbarPetLayout::tileSide;
        const qreal left=(TaskbarPetLayout::tileSide-TaskbarPetLayout::restSide)/2;
        QImage reference(idle.size(),QImage::Format_ARGB32_Premultiplied);reference.fill(Qt::transparent);
        {
            QPainter p(&reference);p.setRenderHint(QPainter::Antialiasing);
            p.scale(scale,scale);p.translate(left,TaskbarPetLayout::restTop);
            p.fillPath(TaskbarPetLayout::bust(TaskbarPetLayout::restingMark()),Qt::white);
        }
        // The lower band is a solid front lip. No toes should protrude outside the arc.
        for(int y=qCeil((TaskbarPetLayout::restTop+.87*TaskbarPetLayout::restSide)*scale);y<side;++y)
            for(int x=0;x<side;++x){
                const int expected=qAlpha(reference.pixel(x,y)),actual=qAlpha(idle.pixel(x,y));
                if(expected==255)QVERIFY(actual>240);
                if(expected==0)QVERIFY(actual<12);
            }
        const QPoint foot(qRound((left+75)*scale),qRound((TaskbarPetLayout::restTop+143)*scale));
        const auto flight=art.render(StartQilin::Flip,.5,StartQilinScenes::flightLift(StartQilin::Flip,.5)).toImage();
        QCOMPARE(flight.pixel(foot+QPoint(0,flight.height()-side)),idle.pixel(foot));
        QVERIFY(qAlpha(art.render(StartQilin::MistStep,.5).toImage().pixel(foot))<12);
        QCOMPARE(art.render(StartQilin::MistStep,1).toImage().pixel(foot),idle.pixel(foot));
    }
    void taskbarPetsShareOpticalHeight(){
        StartQilin art;
        if(art.silhouette().isEmpty())QSKIP("Original Kylin mark not installed");
        const auto mark=art.render(StartQilin::Rest,0);
        for(int side:{32,44,48}){
            const QRectF button(0,0,side,side);
            const int n=qRound(side*qApp->devicePixelRatio());
            auto drawnBounds=[&](bool left){
                QImage image(n,n,QImage::Format_ARGB32_Premultiplied);image.fill(Qt::transparent);
                QPainter p(&image);p.scale(qreal(n)/side,qreal(n)/side);
                p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
                if(left)p.drawPixmap(StartQilin::targetRect(button),mark,QRectF(mark.rect()));
                else p.fillPath(TaskbarPetLayout::bust(TaskbarPetLayout::portrait(button)),Qt::white);
                p.end();QRect bounds;
                for(int y=0;y<n;++y)for(int x=0;x<n;++x)
                    if(qAlpha(image.pixel(x,y))>45)bounds|=QRect(x,y,1,1);
                return bounds;
            };
            const auto left=drawnBounds(true),right=drawnBounds(false);
            QVERIFY(qAbs(left.height()-right.height())<=2);
            QVERIFY(qAbs(left.top()-right.top())<=1);
            QVERIFY(qAbs(left.left()-(n-1-right.right()))<=2);
        }
    }
    void qilinFitsRoundedStartButton(){
        StartQilin art;
        QImage coverage=art.render(StartQilin::Rest,0).toImage();
        {
            QPainter all(&coverage);
            for(int i=1;i<StartQilin::Count;++i){
                const auto move=static_cast<StartQilin::Move>(i);
                const int frames=StartQilin::timing(move).frames;
                for(int f=0;f<frames;++f)all.drawPixmap(0,0,art.render(move,(f+1.)/(frames+1.)));
            }
        }
        for(int size:{32,40,44,48}){
            const QRectF button(0,0,size,size);
            const auto target=StartQilin::targetRect(button);
            QVERIFY(button.contains(target));
            QVERIFY(target.center().x()>button.center().x());
            QCOMPARE(target.center().y(),button.center().y());
            const int n=qRound(size*qApp->devicePixelRatio());
            QImage image(n,n,QImage::Format_ARGB32_Premultiplied);image.fill(Qt::transparent);
            QPainter p(&image);p.scale(qreal(n)/size,qreal(n)/size);
            p.setRenderHint(QPainter::SmoothPixmapTransform);p.drawImage(target,coverage);p.end();
            const qreal radius=n/2.;
            for(int y=0;y<n;++y)for(int x=0;x<n;++x){
                if(qAlpha(image.pixel(x,y))<12)continue;
                const qreal dx=qMax(0.,radius-(x+.5)),dy=y+.5-radius;
                QVERIFY2(dx*dx+dy*dy<=(radius-1)*(radius-1)&&x<n-1,
                         "Every pose and effect must clear the curved dock edge and the next button");
            }
        }
    }
    void qilinGreetsOncePerVisit(){
        StartSettingsFixture config;
        UKUIPanel panel;panel.resize(180,48);
        QPushButton button(&panel);button.setObjectName("StartMenuButton");button.setFixedSize(44,44);
        panel.show();PanelAiStation adapter(&panel);
        QTRY_VERIFY(button.findChild<QTimer*>("qilinGestureFrame"));
        auto *timer=button.findChild<QTimer*>("qilinGestureFrame");
        QVERIFY(timer->isSingleShot());QVERIFY(!timer->isActive());
        QEvent enter(QEvent::Enter),leave(QEvent::Leave);
        auto *wait=button.findChild<QTimer*>("qilinIdleWait");QVERIFY(wait);
        QApplication::sendEvent(&button,&enter);
        QVERIFY(!button.property("petFaceActive").toBool());QVERIFY(!timer->isActive());QVERIFY(!wait->isActive());
        config.setPet(true);QTRY_VERIFY(button.property("petFaceActive").toBool());
        QVERIFY(wait->isSingleShot());QVERIFY(wait->isActive());
        QVERIFY(wait->interval()>=18000&&wait->interval()<=38000);
        QMetaObject::invokeMethod(wait,"timeout");QVERIFY(timer->isActive());QVERIFY(!wait->isActive());
        QTRY_VERIFY(!timer->isActive());QVERIFY(wait->isActive());
        for(int i=1;i<StartQilin::Count-1;++i){
            QApplication::sendEvent(&button,&enter);QApplication::sendEvent(&button,&leave);
        }
        QSet<int> all;int last=-1;
        for(int round=0;round<3;++round){
            QSet<int> seen;
            for(int i=0;i<StartQilin::Count-1;++i){
                QApplication::sendEvent(&button,&enter);QVERIFY(timer->isActive());
                // Each gesture has its own cadence. A full bag visits every move.
                const int beat=timer->interval();QVERIFY(beat!=last);QVERIFY(!seen.contains(beat));
                seen.insert(beat);last=beat;
                QApplication::sendEvent(&button,&leave);QVERIFY(!timer->isActive());
            }
            if(round==0)all=seen;else QCOMPARE(seen,all);
        }
        QSignalSpy frames(timer,&QTimer::timeout);
        QHash<int,StartQilin::Timing> timings;
        for(int i=1;i<StartQilin::Count;++i){
            const auto timing=StartQilin::timing(static_cast<StartQilin::Move>(i));
            const int duration=timing.frames*timing.ms+timing.holdMs;
            QVERIFY(duration>=2000&&duration<=3100);
            timings.insert(timing.ms,timing);
        }
        QElapsedTimer elapsed;elapsed.start();
        QApplication::sendEvent(&button,&enter);
        QVERIFY(timings.contains(timer->interval()));
        const auto expected=timings.value(timer->interval());
        QTRY_VERIFY(!timer->isActive());
        const int played=frames.count();QCOMPARE(played,expected.frames);
        QVERIFY(elapsed.elapsed()>=(expected.frames*expected.ms+expected.holdMs)*.94);
        QVERIFY(wait->isActive()&&wait->interval()>=18000&&wait->interval()<=38000);
        QTest::qWait(180);QCOMPARE(frames.count(),played);
        QApplication::sendEvent(&button,&enter);QVERIFY(timer->isActive());
        QSignalSpy clicks(&button,&QPushButton::clicked);
        QTest::mouseClick(&button,Qt::LeftButton);QCOMPARE(clicks.count(),1);QVERIFY(!timer->isActive());
        panel.hide();QVERIFY(!wait->isActive());panel.show();QTRY_VERIFY(wait->isActive());
        config.setPet(false);QTRY_VERIFY(!button.property("petFaceActive").toBool());
        QVERIFY(!timer->isActive());QVERIFY(!wait->isActive());
    }
    void nativeLayoutClickAndIdle(){
        StartSettingsFixture startConfig;startConfig.setPet(true);
        FakeStation fake;auto bus=QDBusConnection::sessionBus();
        QVERIFY(bus.registerObject("/Cli",&fake,QDBusConnection::ExportScriptableSlots));QVERIFY(bus.registerService("org.ukui.LiquidCli"));
        UKUIPanel panel;panel.resize(660,48);panel.move(20,100);panel.setStyleSheet("UKUIPanel{background:#132b2b;color:white;}");
        auto *row=new QHBoxLayout(&panel);row->setContentsMargins(0,0,0,0);auto *start=new QPushButton(&panel);start->setObjectName("StartMenuButton");start->setFixedSize(44,44);row->addWidget(start);row->addStretch();
        auto *dateWrapper=new QWidget(&panel);dateWrapper->setObjectName("ukui-panel_plugin_QFrame_calendar");
        auto *dates=new QHBoxLayout(dateWrapper);dates->setContentsMargins(0,0,0,0);
        auto *calendar=new QLabel("10:30 星期四\n2026/10/29",dateWrapper);calendar->setObjectName("Calendar");calendar->setFont(QFont("Noto Sans",10));dates->addWidget(calendar);row->addWidget(dateWrapper);
        auto *wrapper=new QWidget(&panel);wrapper->setObjectName("ukui-panel_plugin_QFrame_showdesktop");
        auto *inner=new QHBoxLayout(wrapper);inner->setContentsMargins(0,0,0,0);inner->setSpacing(0);
        auto *desktop=new QWidget(wrapper);desktop->setObjectName("ShowDesktop");desktop->setFixedWidth(12);inner->addWidget(desktop);row->addWidget(wrapper);
        PanelAiStation adapter(&panel);panel.show();
        QTRY_VERIFY(dateWrapper->findChild<QWidget*>("aiStationCluster"));
        auto *cluster=dateWrapper->findChild<QWidget*>("aiStationCluster");auto *orb=dateWrapper->findChild<QAbstractButton*>("aiStationOrb");QVERIFY(orb);
        QTRY_VERIFY(cluster->width()>150);
        QVERIFY(calendar->mapToGlobal(QPoint()).x()+calendar->width()<=orb->mapToGlobal(QPoint()).x());
        QCOMPARE(orb->size(),start->size());QVERIFY(!wrapper->isVisible());
        QVERIFY(start->findChild<QObject*>("lquiStartOrbFace"));QCOMPARE(start->cursor().shape(),Qt::PointingHandCursor);
        QCOMPARE(orb->cursor().shape(),Qt::PointingHandCursor);
        const auto startIdle=start->grab().toImage();QTest::mouseMove(start,start->rect().center());QTest::qWait(500);
        const auto startHover=start->grab().toImage();
        for(const auto point:{QPoint(2,2),QPoint(startIdle.width()-3,2),QPoint(2,startIdle.height()-3)})
            QCOMPARE(startIdle.pixelColor(point),startHover.pixelColor(point)); // no square hover background

        QWidget *corner=nullptr;for(auto *w:QApplication::topLevelWidgets())if(w->objectName()=="aiStationDesktopCorner")corner=w;QVERIFY(corner);
        QCOMPARE(corner->geometry().bottomRight(),QGuiApplication::primaryScreen()->geometry().bottomRight());
        auto *edgeButton=qobject_cast<QAbstractButton*>(corner);QVERIFY(edgeButton);
        const auto hitArea=corner->geometry();
        auto gripBounds=[corner] {
            QImage image(corner->size(),QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            corner->render(&image,QPoint(),QRegion(),QWidget::DrawChildren);
            QRect ink;
            for(int y=0;y<image.height();++y)for(int x=0;x<image.width();++x)
                if(qAlpha(image.pixel(x,y))>32)ink=ink.united(QRect(x,y,1,1));
            return ink;
        };
        corner->setAttribute(Qt::WA_UnderMouse,false);const auto idleGrip=gripBounds();
        corner->setAttribute(Qt::WA_UnderMouse,true);const auto hoverGrip=gripBounds();
        edgeButton->setDown(true);const auto pressedGrip=gripBounds();
        edgeButton->setDown(false);corner->setAttribute(Qt::WA_UnderMouse,false);
        QVERIFY(idleGrip.isValid() && idleGrip.center()==corner->rect().center());
        QVERIFY(hoverGrip.height()>pressedGrip.height() && pressedGrip.height()>idleGrip.height());
        QCOMPARE(corner->geometry(),hitArea);
        const QPoint oldPosition=panel.pos();
        panel.move(corner->geometry().bottomRight()-QPoint(panel.width()-1,panel.height()-1));
        QTRY_COMPARE(cluster->layout()->contentsMargins().right(),corner->width()+4);
        QTRY_VERIFY(orb->mapToGlobal(QPoint(orb->width()-1,0)).x()<corner->geometry().left());
        panel.move(oldPosition);QTRY_COMPARE(cluster->layout()->contentsMargins().right(),2);
        auto *readout=cluster->findChild<QWidget*>("aiStationReadout");QVERIFY(readout);QCOMPARE(readout->property("stationStyle").toString(),QString("minimal"));
        QCOMPARE(calendar->height(),36);QTRY_VERIFY(readout->geometry().right()<calendar->geometry().left());QVERIFY(readout->width()<170);
        {
            // Real refresh path against a local file, without any network.
            QTemporaryDir quotaHome;QVERIFY(quotaHome.isValid());QDir().mkpath(quotaHome.path()+"/ukui");
            const auto oldConfig=qgetenv("XDG_CONFIG_HOME");qputenv("XDG_CONFIG_HOME",quotaHome.path().toUtf8());
            const QString reply=quotaHome.path()+"/reply.json",env=quotaHome.path()+"/ukui/claude-quota.env";
            const auto write=[](const QString &path,const QByteArray &body){QFile f(path);return f.open(QIODevice::WriteOnly)&&f.write(body)==body.size();};
            const auto refresh=[&]{qApp->setProperty("liquidDockClaudeQuota",false);qApp->setProperty("liquidDockClaudeQuota",true);};
            const auto idle=[&]{return cluster->findChildren<QProcess*>().isEmpty();};
            QVERIFY(write(env,"MAGPIE_QUOTA_URL=file://"+reply.toUtf8()+"\n"));
            QVERIFY(write(reply,R"({"data":[{"provider":"claude","windows":[{"name":"5h","used":20,"remaining":80},{"name":"7d","used":30,"remaining":70}]}]})"));
            refresh();QTRY_VERIFY(readout->accessibleDescription().contains("80%"));QVERIFY(readout->accessibleDescription().contains("70%"));QTRY_VERIFY(idle());
            QVERIFY(QFile::remove(reply));
            refresh();QVERIFY(idle());
            QVERIFY2(readout->accessibleDescription().contains("80%"),"one failed refresh keeps the last quota");
            // Serve a different quota over loopback and observe the real curl
            // request, including its credential, before completing the refresh.
            QTcpServer server;
            QVERIFY(server.listen(QHostAddress::LocalHost));
            QByteArray request;
            const QByteArray quota = R"({"data":[{"provider":"claude","windows":[{"name":"5h","used":35,"remaining":65},{"name":"7d","used":45,"remaining":55}]}]})";
            connect(&server,&QTcpServer::newConnection,&server,[&]{
                auto *socket=server.nextPendingConnection();
                connect(socket,&QTcpSocket::readyRead,&server,[&,socket]{
                    request+=socket->readAll();
                    if(!request.contains("\r\n\r\n"))return;
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "
                                  +QByteArray::number(quota.size())+"\r\n\r\n"+quota);
                    socket->disconnectFromHost();
                });
            });
            QVERIFY(write(env,"MAGPIE_QUOTA_URL=http://127.0.0.1:"+QByteArray::number(server.serverPort())
                              +"/quota\nMAGPIE_QUOTA_KEY=loopback-fixture\n"));
            refresh();QVERIFY(!idle());
            QTRY_VERIFY(readout->accessibleDescription().contains("65%"));
            QVERIFY(readout->accessibleDescription().contains("55%"));
            QVERIFY(request.startsWith("GET /quota HTTP/"));
            QVERIFY(request.toLower().contains("\r\nauthorization: bearer loopback-fixture\r\n"));
            QTRY_VERIFY(idle());
            QVERIFY(QFile::remove(env));
            refresh();QVERIFY2(!readout->accessibleDescription().contains("65%"),"removing the configuration clears the quota");
            qApp->setProperty("liquidDockClaudeQuota",false);
            if(oldConfig.isNull())qunsetenv("XDG_CONFIG_HOME");else qputenv("XDG_CONFIG_HOME",oldConfig);
        }
        QEvent enter(QEvent::Enter);QApplication::sendEvent(orb,&enter);QTest::qWait(180);QCOMPARE(fake.calls,0);
        auto *accent=orb->findChild<QWidget*>("aiStationOrbAccent");QVERIFY(accent);QVERIFY(accent->property("animating").toBool());
        QTest::qWait(300);QVERIFY(!accent->property("animating").toBool());QVERIFY(!accent->isVisible());
        auto *leftAccent=start->findChild<QWidget*>("aiStationOrbAccent");QVERIFY(leftAccent);
        QApplication::sendEvent(start,&enter);QVERIFY(!leftAccent->property("animating").toBool());
        QVERIFY(start->findChild<QTimer*>("qilinGestureFrame")->isActive());
        QEvent leaveStart(QEvent::Leave);QApplication::sendEvent(start,&leaveStart);
        QTest::mouseClick(orb,Qt::LeftButton);QTRY_COMPARE(fake.calls,1);QCOMPARE(fake.anchor,QRect(orb->mapToGlobal(QPoint()),orb->size()));
        const int width=panel.width();QTest::qWait(2200);QCOMPARE(panel.width(),width);QCOMPARE(dateWrapper->findChildren<QWidget*>("aiStationCluster").size(),1);
        QContextMenuEvent context(QContextMenuEvent::Mouse,orb->rect().center(),orb->mapToGlobal(orb->rect().center()));QApplication::sendEvent(orb,&context);
        auto *menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());QVERIFY(menu);for(auto *action:menu->actions())if(action->text().contains("设置"))action->trigger();menu->close();
        QTRY_COMPARE(fake.preferences,1);QCOMPARE(fake.settingsAnchor,QRect(orb->mapToGlobal(QPoint()),orb->size()));
        auto chooseCapture=[&](const QString &name){
            QContextMenuEvent e(QContextMenuEvent::Mouse,orb->rect().center(),orb->mapToGlobal(orb->rect().center()));
            QApplication::sendEvent(orb,&e);
            auto *popup=qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if(!popup)return false;
            auto *action=popup->findChild<QAction*>(name);
            if(!action){popup->close();return false;}
            action->trigger();
            return !QApplication::activePopupWidget();
        };
        QVERIFY(chooseCapture("aiStationCaptureNow"));
        QTRY_COMPARE(fake.captures,1);
        QCOMPARE(fake.captureAnchor,QRect(orb->mapToGlobal(QPoint()),orb->size()));
        QVERIFY(!fake.capturePopup);
        QElapsedTimer countdown;countdown.start();
        QVERIFY(chooseCapture("aiStationCaptureDelayed"));
        QTest::qWait(400);QCOMPARE(fake.captures,1);
        QTRY_COMPARE(fake.captures,2);
        QVERIFY(countdown.elapsed()>=3000);
        QVERIFY(!fake.capturePopup);
        QMimeData mime;mime.setText("拖入的说明");QDragEnterEvent drag(orb->rect().center(),Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(orb,&drag);QVERIFY(drag.isAccepted());
        QVERIFY(orb->property("dropHint").toBool()); // "+" feedback while dragging over the orb
        // Release opens quick actions at the orb instead of importing at once.
        auto dropAndMenu=[&](QMimeData &data)->QMenu*{
            QDragEnterEvent enter(orb->rect().center(),Qt::CopyAction,&data,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(orb,&enter);
            QDropEvent drop(orb->rect().center(),Qt::CopyAction,&data,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(orb,&drop);
            if(!drop.isAccepted())return nullptr;
            QElapsedTimer wait;wait.start();
            while(wait.elapsed()<3000){for(auto *m:orb->findChildren<QMenu*>("aiStationDropMenu"))if(m->isVisible())return m;QTest::qWait(20);}
            return nullptr;
        };
        auto *dropMenu=dropAndMenu(mime);QVERIFY(dropMenu);QVERIFY(!orb->property("dropHint").toBool());
        for(const auto &id:QStringList{"todo","organize","translate","summary","explain","polish","insert"})QVERIFY2(dropMenu->findChild<QAction*>("aiStationDrop_"+id),qPrintable(id));
        QVERIFY(dropMenu->geometry().bottom()<=orb->mapToGlobal(QPoint()).y()+2||dropMenu->geometry().top()>=orb->mapToGlobal(QPoint(0,orb->height())).y()-2);
        dropMenu->findChild<QAction*>("aiStationDrop_summary")->trigger();
        QTRY_COMPARE(fake.actionDrops,1);QCOMPARE(fake.action,QString("summary"));QCOMPARE(fake.payload.value("text").toString(),QString("拖入的说明"));
        QCOMPARE(fake.dropAnchor,QRect(orb->mapToGlobal(QPoint()),orb->size()));
        dropMenu=dropAndMenu(mime);QVERIFY(dropMenu);dropMenu->findChild<QAction*>("aiStationDrop_insert")->trigger();
        QTRY_COMPARE(fake.drops,1);QCOMPARE(fake.payload.value("text").toString(),QString("拖入的说明"));
        // Todo goes straight to the calendar's task store, without AI.
        QTemporaryDir calendarDir;QFile fakeData(calendarDir.path()+"/calendar_data.py");QVERIFY(fakeData.open(QIODevice::WriteOnly));
        fakeData.write("import json,os\ndef task_path(): return os.path.join(os.path.dirname(__file__),'tasks.json')\ndef mutate_task(path,request):\n    open(path,'w').write(json.dumps(request))\n");fakeData.close();
        const QString resolver=QFINDTESTDATA("../scripts/drop_todo.py");
        QVERIFY(!resolver.isEmpty());QVERIFY(QFile::copy(resolver,calendarDir.path()+"/drop_todo.py"));
        qputenv("LQUI_CALENDAR_DIR",calendarDir.path().toUtf8());
        QMimeData todo;todo.setText("  项目例会通知\n时间：2026年11月25日 10:00  ");dropMenu=dropAndMenu(todo);QVERIFY(dropMenu);dropMenu->findChild<QAction*>("aiStationDrop_todo")->trigger();
        QTRY_VERIFY(QFileInfo::exists(calendarDir.path()+"/tasks.json"));
        QTRY_VERIFY(orb->toolTip().contains("待办"));
        {QFile out(calendarDir.path()+"/tasks.json");QVERIFY(out.open(QIODevice::ReadOnly));const auto request=QJsonDocument::fromJson(out.readAll()).object();
         QCOMPARE(request.value("action").toString(),QString("add"));QCOMPARE(request.value("title").toString(),QString("项目例会通知 时间：2026年11月25日 10:00"));
         QCOMPARE(request.value("date").toString(),QString("2026-11-25"));}
        qunsetenv("LQUI_CALENDAR_DIR");
        // Dismissing the menu discards the staged drop.
        const int staged=QDir(StationDrop::root()).entryList(QDir::Files).size();
        dropMenu=dropAndMenu(mime);QVERIFY(dropMenu);QCOMPARE(QDir(StationDrop::root()).entryList(QDir::Files).size(),staged+1);
        dropMenu->close();QTRY_COMPARE(QDir(StationDrop::root()).entryList(QDir::Files).size(),staged);
        QCOMPARE(fake.actionDrops,1);QCOMPARE(fake.drops,1);
        // Images get image actions.
        QMimeData picture;QImage image(40,30,QImage::Format_RGB32);image.fill(Qt::white);picture.setImageData(image);
        dropMenu=dropAndMenu(picture);QVERIFY(dropMenu);QVERIFY(dropMenu->findChild<QAction*>("aiStationDrop_ocr"));QVERIFY(!dropMenu->findChild<QAction*>("aiStationDrop_todo"));
        dropMenu->findChild<QAction*>("aiStationDrop_ocr")->trigger();QTRY_COMPARE(fake.actionDrops,2);QCOMPARE(fake.action,QString("ocr"));
        QDragEnterEvent moveOnly(orb->rect().center(),Qt::MoveAction,&mime,Qt::LeftButton,Qt::NoModifier);QApplication::sendEvent(orb,&moveOnly);QVERIFY(!moveOnly.isAccepted());
        auto count=[&]{return QJsonDocument::fromJson(adapter.State().toUtf8()).object()["clusters"].toArray()[0].toObject()["samples"].toInt();};
        // One click toggles once. The second press of a double click must not
        // also hide a pet or launch the station's ordinary toggle action.
        QTemporaryDir petPrefs;QVERIFY(petPrefs.isValid());
        const auto configHome=qgetenv("XDG_CONFIG_HOME");qputenv("XDG_CONFIG_HOME",petPrefs.path().toUtf8());
        const auto dataHome=qgetenv("XDG_DATA_HOME");qputenv("XDG_DATA_HOME",petPrefs.path().toUtf8());
        const QString petDir=petPrefs.path()+"/kylin-ai-pets/gemini";QDir().mkpath(petDir);
        QImage portrait(36,36,QImage::Format_ARGB32);portrait.fill(Qt::magenta);QVERIFY(portrait.save(petDir+"/avatar.png"));
        QImage strip(108,36,QImage::Format_ARGB32);
        for(int x=0;x<108;++x)for(int y=0;y<36;++y)
            strip.setPixelColor(x,y,x<36?Qt::green:(x<72?Qt::yellow:Qt::cyan));
        QVERIFY(strip.save(petDir+"/greeting.png"));
        write(petPrefs.path()+"/kylin-ai-pets/greetings.json",R"({"gemini":{"file":"greeting.png","holdMs":[60,60,60]}})");
        QSettings entry(PetEntry::path(),QSettings::IniFormat);
        entry.setValue("entry/mode","pet");entry.setValue("entry/character","gemini");entry.sync();
        FakePet pet;QVERIFY(bus.registerObject("/Pet",&pet,QDBusConnection::ExportScriptableSlots));
        QVERIFY(bus.registerService("org.ukui.AiPet"));
        const int normalCalls=fake.calls;
        auto *greeting=orb->findChild<QTimer*>("petGreetingEnd");QVERIFY(greeting);QVERIFY(greeting->isSingleShot());
        QTest::mouseClick(orb,Qt::LeftButton);QTRY_COMPARE(pet.toggles,1);
        const auto showsFace=[orb](const QColor &expected) {
            const QImage image=orb->grab().toImage();const QColor pixel=image.pixelColor(image.rect().center());
            // Fractional-scale captures can include a small tint from the native style.
            return qAbs(pixel.red()-expected.red())<32 && qAbs(pixel.green()-expected.green())<32
                && qAbs(pixel.blue()-expected.blue())<32;
        };
        QSignalSpy ticks(greeting,&QTimer::timeout);
        QEvent hover(QEvent::Enter);QApplication::sendEvent(orb,&hover);QVERIFY(greeting->isActive());QVERIFY(orb->toolTip().isEmpty());
        QVERIFY(showsFace(Qt::green));QTRY_COMPARE(ticks.count(),3);
        QVERIFY(!greeting->isActive());QVERIFY(showsFace(Qt::magenta));
        QTest::qWait(200);QCOMPARE(ticks.count(),3);
        QApplication::sendEvent(orb,&hover);QEvent leave(QEvent::Leave);QApplication::sendEvent(orb,&leave);
        QVERIFY(!greeting->isActive());QVERIFY(showsFace(Qt::magenta));
        auto *petWait=orb->findChild<QTimer*>("rightPetIdleWait");QVERIFY(petWait);
        QVERIFY(!petWait->isActive());
        entry.setValue(PetEntry::idleMotionKey,true);entry.sync();
        QTRY_VERIFY(petWait->isActive());QVERIFY(petWait->interval()>=18000&&petWait->interval()<=38000);
        QMetaObject::invokeMethod(petWait,"timeout");QVERIFY(greeting->isActive());QVERIFY(showsFace(Qt::green));
        QTRY_VERIFY(!greeting->isActive());QVERIFY(petWait->isActive());QVERIFY(showsFace(Qt::magenta));
        panel.hide();QVERIFY(!petWait->isActive());panel.show();QTRY_VERIFY(petWait->isActive());
        entry.setValue(PetEntry::idleMotionKey,false);entry.sync();QTRY_VERIFY(!petWait->isActive());
        // Re-select the pet with an installed daily pack. Hover works even with idle off.
        entry.setValue("entry/mode","station");entry.sync();panel.hide();panel.show();
        QImage daily(72,72,QImage::Format_ARGB32);daily.fill(Qt::red);
        { QPainter p(&daily);p.fillRect(0,36,72,36,Qt::blue); }
        QVERIFY(daily.save(petDir+"/daily.png"));
        write(petPrefs.path()+"/kylin-ai-pets/dailies.json",R"({"gemini":{"file":"daily.png","tile":36,"moves":[{"name":"mirror","holdMs":[80,140]},{"name":"candy","holdMs":[90,120]}]}})");
        entry.setValue("entry/mode","pet");entry.sync();panel.hide();panel.show();
        const auto pose=[&](){return showsFace(Qt::red)?0:showsFace(Qt::blue)?1:showsFace(Qt::green)?2:-1;};
        int previous=-1;
        for(int round=0;round<2;++round){
            if(round==1){
                entry.setValue(PetEntry::idleMotionKey,true);entry.sync();panel.hide();panel.show();
                QTRY_VERIFY(petWait->isActive());
            }
            QSet<int> drawn;
            for(int i=0;i<3;++i){
                const bool idle=round==1&&i!=1;
                if(idle)QMetaObject::invokeMethod(petWait,"timeout");else QApplication::sendEvent(orb,&hover);
                const int chosen=pose();
                QVERIFY(chosen>=0&&chosen!=previous&&!drawn.contains(chosen));
                if(round==0&&i==0)QVERIFY(chosen!=2);
                drawn.insert(chosen);previous=chosen;
                if(!idle){
                    QApplication::sendEvent(orb,&leave);
                    if(chosen!=2){QVERIFY(greeting->isActive());QCOMPARE(pose(),chosen);}
                }
                for(int tick=0;tick<4&&greeting->isActive();++tick)QMetaObject::invokeMethod(greeting,"timeout");
                QVERIFY(showsFace(Qt::magenta));QCOMPARE(petWait->isActive(),round==1);
            }
        }
        QMetaObject::invokeMethod(petWait,"timeout");const auto interrupted=pose();
        QApplication::sendEvent(orb,&hover);QVERIFY(pose()>=0&&pose()!=interrupted);QApplication::sendEvent(orb,&leave);
        entry.setValue(PetEntry::idleMotionKey,false);entry.sync();panel.hide();panel.show();
        QTRY_VERIFY(!petWait->isActive());QVERIFY(showsFace(Qt::magenta));
        QTest::mouseClick(orb,Qt::LeftButton);QTRY_COMPARE(pet.toggles,2);
        QTest::mouseClick(orb,Qt::LeftButton);
        QTest::mouseDClick(orb,Qt::LeftButton);
        QTest::mouseRelease(orb,Qt::LeftButton);
        QTRY_COMPARE(fake.petOpens,1);QTest::qWait(QApplication::doubleClickInterval()+80);
        QCOMPARE(pet.toggles,2);QCOMPARE(fake.calls,normalCalls);QCOMPARE(fake.chatPet,QString("gemini"));
        QContextMenuEvent petMenuEvent(QContextMenuEvent::Mouse,orb->rect().center(),orb->mapToGlobal(orb->rect().center()));
        QApplication::sendEvent(orb,&petMenuEvent);
        auto *petMenu=qobject_cast<QMenu*>(QApplication::activePopupWidget());QVERIFY(petMenu);
        auto *openChat=petMenu->findChild<QAction*>("aiStationOpenChat");QVERIFY(openChat);
        QCOMPARE(openChat->text(),QString("和Gemini 星空猫聊天"));petMenu->close();openChat->trigger();
        QTRY_COMPARE(fake.shownAt,1);QCOMPARE(fake.calls,normalCalls);
        const int beforePetDrop=fake.actionDrops;
        dropMenu=dropAndMenu(mime);QVERIFY(dropMenu);dropMenu->findChild<QAction*>("aiStationDrop_translate")->trigger();
        QTRY_COMPARE(fake.actionDrops,beforePetDrop+1);QCOMPARE(fake.payload.value("character").toString(),QString("gemini"));
        QVERIFY(adapter.PetDrop(QStringLiteral("{\"text\":\"diagnosis\"}")));
        auto *petDropMenu=qobject_cast<QMenu*>(QApplication::activePopupWidget());QVERIFY(petDropMenu);
        petDropMenu->findChild<QAction*>("aiStationDrop_translate")->trigger();
        QTRY_COMPARE(fake.actionDrops,beforePetDrop+2);QCOMPARE(fake.payload.value("character").toString(),QString("gemini"));
        QCOMPARE(fake.anchor,QRect(orb->mapToGlobal(QPoint()),orb->size()));
        bus.unregisterService("org.ukui.AiPet");bus.unregisterObject("/Pet");
        if(configHome.isNull())qunsetenv("XDG_CONFIG_HOME");else qputenv("XDG_CONFIG_HOME",configHome);
        if(dataHome.isNull())qunsetenv("XDG_DATA_HOME");else qputenv("XDG_DATA_HOME",dataHome);
        panel.hide();const int samples=count();QTest::qWait(2200);QCOMPARE(count(),samples);
        panel.show();QTRY_VERIFY(count()>samples);
        const QString artifacts=qEnvironmentVariable("AI_STATION_ARTIFACT_DIR");if(!artifacts.isEmpty()){QDir().mkpath(artifacts);panel.grab().save(artifacts+"/station-panel.png");}
        panel.resize(48,660);QTRY_VERIFY(!dateWrapper->findChild<QWidget*>("aiStationCluster"));QVERIFY(calendar->isVisible());
        panel.resize(660,48);QTRY_VERIFY(dateWrapper->findChild<QWidget*>("aiStationCluster"));QVERIFY(calendar->isVisible());
        bus.unregisterService("org.ukui.LiquidCli");bus.unregisterObject("/Cli");
    }
};
QTEST_MAIN(StationTest)
#include "ai_station_test.moc"
