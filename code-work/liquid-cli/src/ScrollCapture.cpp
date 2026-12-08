#include "ScrollCapture.h"
#include <QApplication>
#include <QCursor>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRegion>
#include <QScreen>
#include <QVBoxLayout>
#include <QWidget>

namespace {
Qt::WindowFlags flags(){
    return Qt::Tool|Qt::FramelessWindowHint|Qt::WindowStaysOnTopHint|Qt::WindowDoesNotAcceptFocus
            |Qt::X11BypassWindowManagerHint|Qt::NoDropShadowWindowHint;
}
QRect controlRect(QScreen *screen,const QRect &area,QSize size,bool &overlaps){
    const QRect bounds=screen->availableGeometry();
    const int x=qBound(bounds.left(),area.center().x()-size.width()/2,qMax(bounds.left(),bounds.right()-size.width()+1));
    const int y=qBound(bounds.top(),area.center().y()-size.height()/2,qMax(bounds.top(),bounds.bottom()-size.height()+1));
    for(const auto &point:{QPoint(x,area.bottom()+8),QPoint(x,area.top()-size.height()-8),
                           QPoint(area.right()+8,y),QPoint(area.left()-size.width()-8,y)}){
        const QRect rect(point,size);
        if(bounds.contains(rect)&&!area.adjusted(-3,-3,3,3).intersects(rect))return rect;
    }
    for(auto *other:QGuiApplication::screens()){
        const QRect rect(other->availableGeometry().topLeft()+QPoint(12,12),size);
        if(other!=screen && other->availableGeometry().contains(rect) && !area.adjusted(-3,-3,3,3).intersects(rect))return rect;
    }
    overlaps=true;
    return QRect(QPoint(qMax(bounds.left(),bounds.right()-size.width()+1),bounds.top()),size);
}
}
ScrollCapture::ScrollCapture(QScreen *target,const QRect &selection,const QImage &first,QObject *parent)
    :QObject(parent),screen(target),area(selection),stitch(first),
      controls(new QWidget(nullptr,flags())),border(new QWidget(nullptr,flags()|Qt::WindowTransparentForInput)){
    border->setObjectName("scrollCaptureOutline");border->setAttribute(Qt::WA_ShowWithoutActivating);
    border->setAttribute(Qt::WA_TransparentForMouseEvents);border->setFocusPolicy(Qt::NoFocus);
    const QRect outline=area.adjusted(-4,-4,4,4);
    border->setGeometry(outline);
    border->setMask(QRegion(border->rect()).subtracted(border->rect().adjusted(2,2,-2,-2)));
    border->setStyleSheet("background:#70adf2;");border->show();

    controls->setObjectName("scrollCaptureControls");controls->setWindowTitle("长截图");controls->setAttribute(Qt::WA_ShowWithoutActivating);
    controls->setStyleSheet("#scrollCaptureControls{background:#2c3038;border:1px solid #647585;border-radius:7px;}"
                            "QLabel{color:#f0f4f7;} QPushButton{color:#e3edf4;background:#424b58;border:0;border-radius:4px;padding:4px 10px;}"
                            "QPushButton:hover{background:#53647a;} #scrollCaptureFinish{background:#346753;color:white;}");
    auto *layout=new QHBoxLayout(controls.get());layout->setContentsMargins(9,6,9,6);layout->setSpacing(8);
    thumb=new QLabel;thumb->setFixedSize(38,60);thumb->setAlignment(Qt::AlignCenter);layout->addWidget(thumb);
    auto *column=new QVBoxLayout;layout->addLayout(column);column->setSpacing(3);
    hint=new QLabel;hint->setObjectName("scrollCaptureHint");hint->setFixedWidth(244);hint->setWordWrap(true);hint->setFixedHeight(hint->fontMetrics().height()*2+3);column->addWidget(hint);
    auto *actions=new QHBoxLayout;column->addLayout(actions);
    heightLabel=new QLabel;heightLabel->setObjectName("scrollCaptureHeight");actions->addWidget(heightLabel,1);
    auto *cancel=new QPushButton("取消");cancel->setObjectName("scrollCaptureCancel");actions->addWidget(cancel);
    auto *accept=new QPushButton("完成");accept->setObjectName("scrollCaptureFinish");actions->addWidget(accept);
    connect(accept,&QPushButton::clicked,this,[this]{finish(true);});
    connect(cancel,&QPushButton::clicked,this,[this]{finish(false);});
    updatePreview();controls->setFixedSize(controls->sizeHint());
    controls->setGeometry(controlRect(target,area,controls->size(),overlaps));
    cornerTrigger=QRect(target->geometry().topRight()-QPoint(29,0),QSize(30,24));
    hint->setText(overlaps?"滚动正文；移到屏幕右上角可完成或取消。":"正在准备长截图…");
    controls->show();controls->raise();elapsed.start();visibleUntil=1800;
    connect(target,&QScreen::geometryChanged,this,[this]{stopWithMessage("屏幕布局已变化，可完成已截部分或取消。");});
    connect(target,&QScreen::logicalDotsPerInchChanged,this,[this]{stopWithMessage("屏幕缩放已变化，可完成已截部分或取消。");});
    connect(qApp,&QGuiApplication::screenRemoved,this,[this](QScreen *removed){
        if(!screen || removed==screen || overlaps || removed->geometry().contains(controls->geometry().center()))
            stopWithMessage("屏幕布局已变化，可完成已截部分或取消。");
    });
    connect(&timer,&QTimer::timeout,this,&ScrollCapture::poll);timer.start(65);
}
ScrollCapture::~ScrollCapture()=default;
void ScrollCapture::updatePreview(){
    heightLabel->setText(QString("已截 %1 px").arg(stitch.height()));
    thumb->setPixmap(QPixmap::fromImage(stitch.preview(thumb->size())));
}
void ScrollCapture::stopWithMessage(const QString &message){
    if(done)return;
    stopped=true;timer.stop();border->hide();hint->setText(message);
    if(!QGuiApplication::screenAt(controls->geometry().center())&&QGuiApplication::primaryScreen())
        controls->move(QGuiApplication::primaryScreen()->availableGeometry().topLeft()+QPoint(8,8));
    controls->show();
}
void ScrollCapture::poll(){
    if(overlaps){
        const auto cursor=QCursor::pos();
        if(cornerTrigger.contains(cursor))visibleUntil=qMax(visibleUntil,elapsed.elapsed()+qint64(800));
        const bool show=elapsed.elapsed()<visibleUntil ||
                        (controls->isVisible() && controls->geometry().contains(cursor));
        if(show){if(!controls->isVisible())controls->show();return;}
        if(controls->isVisible()){
            controls->hide();cleanAfter=elapsed.elapsed()+150;return;
        }
    }
    if(elapsed.elapsed()>=cleanAfter)sample();
}
void ScrollCapture::sample(){
    if(!screen || !screen->geometry().contains(area)){stopWithMessage("选区屏幕已变化，可完成已截部分。");return;}
    const QPoint at=area.topLeft()-screen->geometry().topLeft();
    const QImage frame=screen->grabWindow(0,at.x(),at.y(),area.width(),area.height()).toImage();
    if(frame.isNull()){stopWithMessage("无法读取选区，可完成已截部分或取消。");return;}
    ingest(frame);
}
void ScrollCapture::ingest(const QImage &frame){
    ScrollStitcher::Result result;
    if(!primed){
        // KWin can animate the selection/previous window. Its frozen screenshot
        // is not necessarily the image actually displayed after the editor hides.
        if(liveSeed.isNull()){liveSeed=frame;return;}
        ScrollStitcher live(liveSeed);
        const auto movement=live.add(frame);
        if(movement==ScrollStitcher::NoOverlap){
            liveSeed=frame;
            hint->setText("请稍停一下，等待选区画面稳定。");return;
        }
        if(movement==ScrollStitcher::LimitReached){stopWithMessage("选区太大，可完成或取消。");return;}
        if(stitch.add(liveSeed)==ScrollStitcher::NoOverlap || stitch.add(frame)==ScrollStitcher::NoOverlap)
            stitch=std::move(live);
        liveSeed={};primed=true;updatePreview();
        hint->setText(overlaps?"移到屏幕右上角可完成或取消。":"在选区内上下滚动，完成后返回截图工具。");
        result=movement;
    } else result=stitch.add(frame);

    const auto time=elapsed.elapsed();
    if(result==ScrollStitcher::NoOverlap && time-lastRecovery>=260){
        lastRecovery=time;result=stitch.recover(frame);
    }
    quietFrames=result==ScrollStitcher::Unchanged?qMin(quietFrames+1,8):0;
    const int interval=quietFrames==8?120:65;
    if(timer.interval()!=interval)timer.setInterval(interval);
    if(result==ScrollStitcher::LimitReached){stopWithMessage("已到长图大小上限，请点完成。");return;}
    if(result==ScrollStitcher::NoOverlap){
        if(missingSince<0)missingSince=time;
        if(!unaligned && time-missingSince>=420){
            unaligned=true;
            hint->setText("暂时没接上，长图已保留。请稍往回滚，慢一点再继续。");
            hint->setStyleSheet("color:#ffcd7d;");border->setStyleSheet("background:#edbb65;");
            if(overlaps){visibleUntil=time+1300;controls->show();}
        }
        return;
    }
    missingSince=-1;
    if(unaligned){
        unaligned=false;hint->setStyleSheet({});border->setStyleSheet("background:#70adf2;");
        hint->setText("已重新对齐，可以继续滚动。");
    }
    if(result==ScrollStitcher::Extended)updatePreview();
}

void ScrollCapture::finish(bool accept){
    if(done)return;
    done=true;timer.stop();
    if(accept&&!stopped&&overlaps){
        // The completion button may be inside a full-screen selection. Give
        // the underlying window a clean expose before taking the final frame.
        controls->hide();border->hide();
        QTimer::singleShot(180,this,[this]{
            if(screen&&screen->geometry().contains(area)){
                auto at=area.topLeft()-screen->geometry().topLeft();
                auto frame=screen->grabWindow(0,at.x(),at.y(),area.width(),area.height()).toImage();
                if(!frame.isNull())stitch.add(frame);
            }
            deliver(true);
        });
        return;
    }
    if(accept&&!stopped&&elapsed.elapsed()>=cleanAfter)sample();
    deliver(accept);
}
void ScrollCapture::deliver(bool accept){
    auto result=accept?stitch.image():QImage();
    if(accept&&result.isNull()){
        done=false;stopWithMessage("内存不足，无法合成长图。可取消并返回原截图。");return;
    }
    controls->hide();border->hide();emit finished(result,stitch.addedAbove());
}
