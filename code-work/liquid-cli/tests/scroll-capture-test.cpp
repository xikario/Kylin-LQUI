#include "ScrollStitcher.h"
#include "CaptureEditor.h"
#include "Drawer.h"
#include "RegionCapture.h"
#include <QClipboard>
#include <QTemporaryDir>
#include <QProcess>
#include <QtTest>
#include <QGraphicsView>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>

namespace {
QImage document(int w,int h) {
    QImage img(w,h,QImage::Format_RGB32);img.fill(QColor("#f3f5f2"));
    QPainter p(&img);
    for(int y=0;y<h;y+=32){
        const int n=y/32;
        p.fillRect(4,y+1,5,25,QColor::fromHsv(n*37%360,180,175));
        p.setPen(Qt::black);p.drawText(16,y+18,QString("Row %1  %2").arg(n).arg(QString(n%13+1,'X')));
        for(int j=0;j<12;++j){
            const int a=(n*7+j*5+n*j*3)%25;
            p.fillRect(w-120+j*9,y+29-a,5,a+1,QColor::fromHsv((n*29+j*7)%360,160,150));
        }
    }
    return img;
}
QWidget *controls(){
    for(auto *w:QApplication::topLevelWidgets())
        if(w->isVisible()&&w->objectName()=="scrollCaptureControls")return w;
    return nullptr;
}
}
class ScrollTest:public QObject{
    Q_OBJECT
private slots:
    void bidirectional(){
        const auto img=document(342,2000);const int h=300;
        ScrollStitcher s(img.copy(0,400,img.width(),h));
        auto add=[&](int y){return s.add(img.copy(0,y,img.width(),h));};
        QCOMPARE(add(560),ScrollStitcher::Extended);QCOMPARE(s.height(),460);
        QCOMPARE(add(710),ScrollStitcher::Extended);
        QCOMPARE(add(710),ScrollStitcher::Unchanged);
        const auto before=s.image();QCOMPARE(add(1450),ScrollStitcher::NoOverlap);
        QCOMPARE(add(1450),ScrollStitcher::NoOverlap);QCOMPARE(s.image(),before);
        QCOMPARE(add(710),ScrollStitcher::Unchanged);
        QCOMPARE(add(540),ScrollStitcher::Revisited);QCOMPARE(add(370),ScrollStitcher::Extended);
        QCOMPARE(add(200),ScrollStitcher::Extended);QCOMPARE(add(40),ScrollStitcher::Extended);
        QCOMPARE(add(0),ScrollStitcher::Extended);QCOMPARE(s.addedAbove(),400);
        QCOMPARE(add(160),ScrollStitcher::Revisited);QCOMPARE(s.image(),img.copy(0,0,img.width(),1010));
    }
    void reacquireEarlierPartOfLongChat(){
        const auto page=document(412,2200);const int h=312;
        auto frame=[&](int y){return page.copy(0,y,page.width(),h);};
        ScrollStitcher stitch(frame(200));
        for(int y:{380,560,740,920})QCOMPARE(stitch.add(frame(y)),ScrollStitcher::Extended);
        const auto known=stitch.image();QCOMPARE(stitch.add(frame(280)),ScrollStitcher::NoOverlap);
        QCOMPARE(stitch.recover(frame(280)),ScrollStitcher::Revisited);QCOMPARE(stitch.image(),known);
        QCOMPARE(stitch.add(frame(140)),ScrollStitcher::Extended);QCOMPARE(stitch.addedAbove(),60);
        QCOMPARE(stitch.add(frame(1770)),ScrollStitcher::NoOverlap);
        QCOMPARE(stitch.recover(frame(1770)),ScrollStitcher::NoOverlap);
        QCOMPARE(stitch.image(),page.copy(0,140,page.width(),920+h-140));
    }
    void fractionalBrowserFramesWithHover(){
        auto page=document(800,1600);page.invertPixels();
        const int h=380;
        auto frame=[&](int y,int phase){
            auto image=page.copy(0,y,page.width(),h);
            for(int j=0;j<h;++j){
                auto *row=reinterpret_cast<QRgb*>(image.scanLine(j));
                const auto *next=reinterpret_cast<const QRgb*>(page.constScanLine(y+j+1));
                for(int x=0;x<image.width();++x){
                    const int a=3-phase;
                    row[x]=qRgb((a*qRed(row[x])+phase*qRed(next[x]))/3,(a*qGreen(row[x])+phase*qGreen(next[x]))/3,(a*qBlue(row[x])+phase*qBlue(next[x]))/3);
                }
            }
            QPainter p(&image);p.fillRect(600+phase*4,110,48,20,QColor("#434851"));return image;
        };
        ScrollStitcher stitch(frame(100,0));int phase=0;
        for(int y:{165,233,318,386,461,400,309,220,135,72,0}){
            phase=(phase+1)%3;QVERIFY(stitch.add(frame(y,phase))!=ScrollStitcher::NoOverlap);
        }
        QVERIFY(std::abs(stitch.height()-(461+h))<=2);QVERIFY(std::abs(stitch.addedAbove()-100)<=2);
    }
    void repeatedRowsAreAmbiguous(){
        const auto tile=document(310,64);QImage paper(310,960,QImage::Format_RGB32);
        QPainter p(&paper);for(int y=0;y<paper.height();y+=64)p.drawImage(0,y,tile);p.end();
        ScrollStitcher s(paper.copy(0,0,310,320));
        QCOMPARE(s.add(paper.copy(0,57,310,320)),ScrollStitcher::NoOverlap);
        QCOMPARE(s.height(),320);
    }
    void liveRegion(){
        QScrollArea window;window.setFrameStyle(QFrame::NoFrame);
        window.setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);window.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        const int w=336,h=224;auto *screen=QGuiApplication::primaryScreen();const auto dpr=screen->devicePixelRatio();
        const auto page=document(qRound((w+24)*dpr),qRound(1440*dpr));QPixmap pix=QPixmap::fromImage(page);pix.setDevicePixelRatio(dpr);
        auto *body=new QLabel;body->setPixmap(pix);body->setFixedSize(w+24,1440);window.setWidget(body);
        window.setFixedSize(w+24,h+24);window.move(screen->availableGeometry().topLeft()+QPoint(140,110));window.show();
        auto *scroll=window.verticalScrollBar();scroll->setValue(200);
        QTest::qWait(100);QRect region(window.viewport()->mapToGlobal(QPoint(12,12)),QSize(w,h));
        auto first=screen->grabWindow(0,region.x()-screen->geometry().x(),region.y()-screen->geometry().y(),w,h).toImage();
        first.setDevicePixelRatio(1);QCOMPARE(first.size(),QSize(qRound(w*dpr),qRound(h*dpr)));
        // KWin can leave a dimmed frame in the frozen selection during a window animation.
        {QPainter p(&first);p.fillRect(first.rect(),QColor(0,0,0,160));}
        CaptureEditor editor(first,nullptr,region);editor.show();QTest::qWait(80);
        auto *longButton=editor.findChild<QPushButton*>("captureScroll");QVERIFY(longButton&&longButton->isVisible());longButton->click();
        QTRY_VERIFY(controls());QVERIFY(!editor.isVisible());auto *panel=controls();QVERIFY(!panel->geometry().intersects(region));
        auto *height=panel->findChild<QLabel*>("scrollCaptureHeight");auto *hint=panel->findChild<QLabel*>("scrollCaptureHint");
        auto checkHeight=[&](int n){return height->text().contains(QString(" %1 px").arg(qRound(n*dpr)));};
        auto move=[&](int to){scroll->setValue(to);QTest::qWait(330);};
        QTRY_VERIFY_WITH_TIMEOUT(hint->text().contains("在选区内"),2500);move(328);QVERIFY(checkHeight(h+128));QVERIFY(!hint->text().contains("回滚"));
        move(448);QVERIFY(checkHeight(h+248));
        move(1070);QTRY_VERIFY_WITH_TIMEOUT(hint->text().contains("回滚"),1200);QVERIFY(checkHeight(h+248));
        move(448);QVERIFY(!hint->text().contains("回滚"));
        move(320);move(200);move(72);move(0);QVERIFY(checkHeight(h+448));
        panel->findChild<QPushButton*>("scrollCaptureFinish")->click();
        QTRY_VERIFY(editor.isVisible());auto out=editor.renderedImage().convertToFormat(QImage::Format_RGB32);
        const auto reference=page.copy(qRound(12*dpr),qRound(12*dpr),qRound(w*dpr),qRound((h+448)*dpr));
        QCOMPARE(out,reference);QVERIFY(longButton->isHidden());
    }
    void captureEntryWithRealWheel(){
        QTemporaryDir temporary;QVERIFY(temporary.isValid());Settings settings;settings.file=temporary.filePath("settings.json");
        settings.directory=temporary.path();settings.command="/bin/false";settings.normalize();
        Drawer drawer(settings,temporary.filePath("history"));
        QScrollArea window;window.setFrameStyle(QFrame::NoFrame);
        window.setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);window.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        const int w=340,h=200;auto *screen=QGuiApplication::primaryScreen();const auto dpr=screen->devicePixelRatio();
        auto page=document(qRound((w+24)*dpr),qRound(1200*dpr));
        QPixmap pix=QPixmap::fromImage(page);pix.setDevicePixelRatio(dpr);
        auto *body=new QLabel;body->setFixedSize(w+24,1200);body->setPixmap(pix);window.setWidget(body);
        window.resize(w+24,h+24);window.move(220,120);window.show();window.raise();
        auto *bar=window.verticalScrollBar();bar->setSingleStep(16);bar->setValue(200);QTest::qWait(150);
        const QRect region(window.viewport()->mapToGlobal(QPoint(12,12)),QSize(w,h));
        drawer.CaptureAt(300,600,40,40);
        RegionCapture *overlay=nullptr;
        auto findOverlay=[&]{
            for(auto *win:QApplication::topLevelWidgets())if(auto *capture=qobject_cast<RegionCapture*>(win))
                if(capture->isVisible()&&capture->geometry().contains(region.center()))return capture;
            return static_cast<RegionCapture*>(nullptr);
        };
        QTRY_VERIFY((overlay=findOverlay())!=nullptr);
        QTest::mousePress(overlay,Qt::LeftButton,Qt::NoModifier,overlay->mapFromGlobal(region.topLeft()));
        QTest::mouseRelease(overlay,Qt::LeftButton,Qt::NoModifier,overlay->mapFromGlobal(region.bottomRight()));
        QTRY_VERIFY(drawer.findChild<CaptureEditor*>());auto *editor=drawer.findChild<CaptureEditor*>();
        editor->findChild<QPushButton*>("captureScroll")->click();QTRY_VERIFY(controls());
        QTest::qWait(300);
        const auto center=region.center();
        QCOMPARE(QProcess::execute("xdotool",{"mousemove",QString::number(qRound(center.x()*dpr)),QString::number(qRound(center.y()*dpr))}),0);
        int low=bar->value(),high=low;
        for(int button:{5,5,4,4,4,4,4,5,5,5,5,5,5}){
            QCOMPARE(QProcess::execute("xdotool",{"click",QString::number(button)}),0);
            QTest::qWait(220);low=qMin(low,bar->value());high=qMax(high,bar->value());
        }
        QVERIFY(high>200&&low<200);
        controls()->findChild<QPushButton*>("scrollCaptureFinish")->click();QTRY_VERIFY(editor->isVisible());
        editor->findChild<QPushButton*>("captureCopy")->click();
        const auto expected=page.copy(qRound(12*dpr),qRound((low+12)*dpr),qRound(w*dpr),qRound((high+h-low)*dpr));
        QTRY_COMPARE(QApplication::clipboard()->image().size(),expected.size());
        QCOMPARE(QApplication::clipboard()->image().convertToFormat(QImage::Format_RGB32),expected);
    }
    void fullScreenControlsStayOutOfImage(){
        auto *screen=QGuiApplication::primaryScreen();const QRect region=screen->geometry();
        const qreal dpr=screen->devicePixelRatio();
        const auto page=document(qRound(region.width()*dpr),qRound((region.height()+200)*dpr));
        QPixmap pix=QPixmap::fromImage(page);pix.setDevicePixelRatio(dpr);
        QScrollArea window;window.setWindowFlags(Qt::Window|Qt::FramelessWindowHint|Qt::X11BypassWindowManagerHint);
        window.setFrameStyle(QFrame::NoFrame);window.setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        window.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);auto *body=new QLabel;
        body->setFixedSize(region.width(),region.height()+200);body->setPixmap(pix);window.setWidget(body);
        window.setGeometry(region);window.show();QCursor::setPos(region.center());QTest::qWait(120);
        auto initial=screen->grabWindow(0).toImage();initial.setDevicePixelRatio(1);
        QCOMPARE(initial.convertToFormat(QImage::Format_RGB32),page.copy(0,0,page.width(),qRound(region.height()*dpr)));
        CaptureEditor editor(initial,nullptr,region);editor.show();editor.findChild<QPushButton*>("captureScroll")->click();
        QTRY_VERIFY(controls());auto *panel=controls();QVERIFY(region.contains(panel->geometry()));
        QTRY_VERIFY_WITH_TIMEOUT(!panel->isVisible(),3500);
        window.verticalScrollBar()->setValue(96);QCOMPARE(window.verticalScrollBar()->value(),96);
        QTRY_VERIFY_WITH_TIMEOUT(panel->findChild<QLabel*>("scrollCaptureHeight")->text().contains(
            QString(" %1 px").arg(qRound((region.height()+96)*dpr))),2000);
        QCursor::setPos(region.topRight()+QPoint(-3,3));QTRY_VERIFY(panel->isVisible());
        panel->findChild<QPushButton*>("scrollCaptureFinish")->click();QTRY_VERIFY(editor.isVisible());
        const auto out=editor.renderedImage().convertToFormat(QImage::Format_RGB32);
        QCOMPARE(out,page.copy(0,0,page.width(),qRound((region.height()+96)*dpr)));
    }
    void cancelRestoresOriginal(){
        auto *screen=QGuiApplication::primaryScreen();const QRect region(screen->availableGeometry().topLeft()+QPoint(30,30),QSize(180,160));
        const auto img=document(180,160);CaptureEditor editor(img,nullptr,region);editor.show();
        editor.findChild<QPushButton*>("captureScroll")->click();QTRY_VERIFY(controls());
        controls()->findChild<QPushButton*>("scrollCaptureCancel")->click();
        QTRY_VERIFY(editor.isVisible());QCOMPARE(editor.renderedImage(),img.convertToFormat(QImage::Format_ARGB32_Premultiplied));QVERIFY(editor.findChild<QPushButton*>("captureScroll")->isVisible());
    }
};
QTEST_MAIN(ScrollTest)
#include "scroll-capture-test.moc"
