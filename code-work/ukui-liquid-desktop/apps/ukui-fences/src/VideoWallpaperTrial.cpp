#include "VideoWallpaperTrial.h"
#include "../../../shared/async-work/AsyncProcessStop.h"
#include "VideoWallpaperCache.h"
#include "VideoWallpaperRegion.h"
#include "../../../shared/async-work/BackgroundTask.h"
#include <QApplication>
#include <QChildEvent>
#include <QDebug>
#include <QDynamicPropertyChangeEvent>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QWidget>
#include <QtMath>

VideoWallpaperTrial::VideoWallpaperTrial(QWidget *canvas,std::function<void(const QImage &)> poster,
    std::function<void()> restore,std::function<QRegion()> overlay)
    :QObject(canvas),canvas(canvas),poster(poster),restore(restore),overlay(overlay) {
    geometryTimer.setSingleShot(true);geometryTimer.setInterval(16);
    connect(&geometryTimer,&QTimer::timeout,this,[this]{sendGeometry();});
    watchWidget(canvas);
    for(auto *child:canvas->findChildren<QWidget *>(QString(),Qt::FindDirectChildrenOnly))watchWidget(child);
}
void VideoWallpaperTrial::prepareProcess() {
    process=new QProcess(this);
    connect(process,&QProcess::started,this,[this]{sendGeometry();});
    connect(process,&QProcess::readyReadStandardOutput,this,[this]{receive();});
    connect(process,&QProcess::readyReadStandardError,this,[this]{
        errorOutput+=process->readAllStandardError();int newline;
        while((newline=errorOutput.indexOf('\n'))>=0){
            const auto line=errorOutput.left(newline);errorOutput.remove(0,newline+1);
            if(line.startsWith("video X11 error "))qWarning().noquote()<<QString::fromUtf8(line);
        }
        if(errorOutput.size()>4096)errorOutput.clear();
    });
    connect(process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus){
        if(enabled){reason=QString("player exited (%1)").arg(code);stop();state="error";if(changed)changed();}
    });
    connect(process,&QProcess::errorOccurred,this,[this](QProcess::ProcessError error){
        if(enabled && error==QProcess::FailedToStart){reason="cannot start player";stop();state="error";if(changed)changed();}
    });
}
VideoWallpaperTrial::~VideoWallpaperTrial(){restore={};changed={};stop();}
bool VideoWallpaperTrial::start(const QString &path) {
    const auto file=QFileInfo(path);
    if(QGuiApplication::platformName()!="xcb" || !file.isFile() || file.suffix().toLower()!="mp4")return false;
    // PyGObject/Gio belongs to the distribution Python. A user Python or venv
    // earlier in PATH may not have it, even when the system package is installed.
    const QString python=QStandardPaths::findExecutable("python3",
        {QStringLiteral("/usr/bin"),QStringLiteral("/bin")});
    const QString ffmpeg=QStandardPaths::findExecutable("ffmpeg");
    QString helper=QStandardPaths::findExecutable("ukui-fences-video-trial");
    if(helper.isEmpty())helper=QStringLiteral(UKUI_FENCES_VIDEO_TRIAL_PATH);
    if(python.isEmpty() || ffmpeg.isEmpty() || !QFileInfo::exists(helper))return false;
    stop();enabled=true;state="preparing";reason.clear();loops=0;playback={};source=file.canonicalFilePath();
    if(changed)changed();
    const auto stamp=++revision;const auto video=source;
    const auto failed = [this,stamp] {
        if(!enabled || stamp!=revision)return;
        reason="cannot decode first frame";stop();state="error";if(changed)changed();
    };
    if (!BackgroundTask::run(this,[ffmpeg,video]{
        const QImage cached=VideoWallpaperCache::poster(video);
        if(!cached.isNull())return cached;
        QProcess decode;decode.start(ffmpeg,{"-hide_banner","-loglevel","error","-nostdin","-threads","2",
            "-i",video,"-an","-frames:v","1","-vf","scale=1920:-2","-f","image2pipe","-vcodec","png","pipe:1"});
        if(!decode.waitForFinished(15000)){decode.kill();decode.waitForFinished(500);return QImage();}
        if(decode.exitCode()!=0)return QImage();
        const QImage image=QImage::fromData(decode.readAllStandardOutput(),"PNG");
        VideoWallpaperCache::saveImage(VideoWallpaperCache::directory(video), "poster.png", image);
        return image;
    },[this,stamp,python,helper,failed](const QImage &image){
        if(!enabled || stamp!=revision)return;
        if(image.isNull()){failed();return;}
        poster(image);state="starting";
        if(changed)changed();
        auto launch=[this,stamp,python,helper]{
            if(!enabled || stamp!=revision)return;
            prepareProcess();process->setProcessEnvironment(QProcessEnvironment::systemEnvironment());
            process->start(python,{"-I","-u",helper,"--parent",QString::number(canvas->winId()),"--file",source});
        };
        if(retiring && retiring->state()!=QProcess::NotRunning)
            connect(retiring,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[launch]{launch();});
        else launch();
    },failed)) { failed(); return false; }
    return true;
}
void VideoWallpaperTrial::stop() {
    const bool wasEnabled=enabled;enabled=false;++revision;geometryTimer.stop();
    if(process){
        auto *old=process;process=nullptr;retiring=old;
        if(old->state()!=QProcess::NotRunning)old->write("{\"command\":\"quit\"}\n");
        retireProcess(old,this,1200,false);
    }
    output.clear();lastGeometry.clear();errorOutput.clear();state="stopped";
    if(wasEnabled && restore)restore();
    if(wasEnabled && changed)changed();
}
QString VideoWallpaperTrial::status() const {
    auto result=QJsonObject{{"active",enabled},{"state",state},
        {"reason",reason},{"loops",loops},{"pid",double(process?process->processId():0)},
        {"posterOnlyGlass",true},{"source",source}};
    for(auto it=playback.constBegin();it!=playback.constEnd();++it)result.insert(it.key(),it.value());
    return QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact));
}
void VideoWallpaperTrial::receive() {
    output+=process->readAllStandardOutput();if(output.size()>65536){output.clear();return;}
    int newline;
    while((newline=output.indexOf('\n'))>=0){
        const auto line=output.left(newline);output.remove(0,newline+1);
        const auto message=QJsonDocument::fromJson(line).object();if(message.isEmpty())continue;
        if(message.value("event")=="error"){reason=message.value("reason").toString();stop();state="error";if(changed)changed();return;}
        if(message.value("event")=="stats" && message.value("decoder")=="vaapi")
            playback.insert("hardwareReady",true);
        if(message.contains("state"))state=message.value("state").toString();
        if(message.contains("loops"))loops=message.value("loops").toInt();
        for(const char *key:{"decoder","sourceFps","decodedFps","displayFps","frameDrops",
            "decoderDrops","delayedFrames","position","width","height","originalSource","visibleFraction","covered","battery"})
            if(message.contains(key))playback.insert(key,message.value(key));
        if(changed)changed();
    }
}
void VideoWallpaperTrial::refreshGeometry(){lastGeometry.clear();scheduleGeometry();}
void VideoWallpaperTrial::watchWidget(QWidget *widget) {
    if(watchedWidgets.contains(widget))return;
    watchedWidgets.insert(widget);widget->installEventFilter(this);
    connect(widget,&QObject::destroyed,this,[this](QObject *object){
        watchedWidgets.remove(object);lastMasks.remove(object);scheduleGeometry();
    });
}
void VideoWallpaperTrial::scheduleGeometry(){if(enabled&&!geometryTimer.isActive())geometryTimer.start();}
void VideoWallpaperTrial::sendGeometry() {
    if(!enabled || !process || process->state()!=QProcess::Running)return;
    // Children publish device-pixel regions so fractional scaling keeps their
    // antialiased outline instead of rounding it out to poster-coloured stairs.
    const qreal dpr=canvas->devicePixelRatioF();
    QRegion free(QRect(0,0,qRound(canvas->width()*dpr),qRound(canvas->height()*dpr)));
    for(auto *child:canvas->findChildren<QWidget *>(QString(),Qt::FindDirectChildrenOnly)){
        if(!child->isVisible() || child->isWindow())continue;
        free-=VideoWallpaperRegion::painted(child).translated(qRound(child->x()*dpr),qRound(child->y()*dpr));
    }
    if(overlay)free-=VideoWallpaperRegion::toDevice(overlay(),dpr);QJsonArray rectangles;
    for(const auto &rect:free)rectangles.append(QJsonArray{rect.x(),rect.y(),rect.width(),rect.height()});
    const auto geometry=QJsonDocument(QJsonObject{{"command","geometry"},{"width",qRound(canvas->width()*dpr)},
        {"height",qRound(canvas->height()*dpr)},{"visible",canvas->isVisible()&&!canvas->isMinimized()},
        {"rects",rectangles}}).toJson(QJsonDocument::Compact)+'\n';
    if(geometry!=lastGeometry){lastGeometry=geometry;process->write(geometry);}
}
bool VideoWallpaperTrial::eventFilter(QObject *object,QEvent *event) {
    if(object==canvas && event->type()==QEvent::ChildPolished)
        if(auto *child=qobject_cast<QWidget *>(static_cast<QChildEvent *>(event)->child()))watchWidget(child);
    switch(event->type()){
    case QEvent::DynamicPropertyChange:
        if(static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName()==VideoWallpaperRegion::propertyName)
            scheduleGeometry();
        break;
    case QEvent::Move:case QEvent::Resize:case QEvent::Show:case QEvent::Hide:
    case QEvent::WindowStateChange:scheduleGeometry();break;
    case QEvent::Paint: {
        // Painting digits/clocks does not change the video cutout. Masks may
        // change without a resize, so retain that check instead of dropping it.
        if(auto *widget=qobject_cast<QWidget *>(object)) {
            const QRegion mask=VideoWallpaperRegion::painted(widget);
            const QRegion extra=object==canvas && overlay ? overlay() : QRegion();
            if(!lastMasks.contains(object) || lastMasks.value(object)!=mask
                || (object==canvas && lastOverlay!=extra)) {
                lastMasks.insert(object,mask);
                if(object==canvas)lastOverlay=extra;
                scheduleGeometry();
            }
        }
        break;
    }
    default:break;
    }return false;
}
