#include "WiredProjection.h"
#include "../../../shared/effects/CastingWatch.h"
#include <QGuiApplication>
#include <QRegularExpression>
#include <QScreen>
#include <X11/extensions/randr.h>
#include <xcb/xcb.h>
#include <cstdlib>

QString WiredProjection::activeOutput(const QByteArray &query){
    static const QRegularExpression output(QStringLiteral("^(\\S+) (connected|disconnected)\\b(.*)$"));
    static const QRegularExpression mode(QStringLiteral("^ (?:primary )?\\d+x\\d+[+-]\\d+[+-]\\d+"));
    bool internal=false;
    int active=0;
    QStringList external;
    for(const auto &line:query.split('\n')){
        const auto match=output.match(QString::fromLatin1(line));
        if(!match.hasMatch())continue;
        const QString name=match.captured(1);
        if(name.startsWith("eDP",Qt::CaseInsensitive)||name.startsWith("LVDS",Qt::CaseInsensitive)||name.startsWith("DSI",Qt::CaseInsensitive))internal=true;
        if(match.captured(2)!="connected"||!mode.match(match.captured(3)).hasMatch())continue;
        ++active;
        if(name.startsWith("DP",Qt::CaseInsensitive)||name.startsWith("DisplayPort",Qt::CaseInsensitive)||name.startsWith("HDMI",Qt::CaseInsensitive))external.append(name);
    }
    // A workstation with a single desktop monitor is its ordinary single-screen session.
    return !external.isEmpty() && (internal || active>1)?external.join(", "):QString();
}

WiredProjection::WiredProjection(LquiEffects::CastingWatch *state):QObject(state),watch(state){
    if(QGuiApplication::platformName()!="xcb")return;
    // Qt may expose a pair of cloned outputs as a single QScreen. Inspect the
    // physical outputs on RandR topology events, even if the Qt screen count is unchanged.
    auto *connection=xcb_connect(nullptr,nullptr);
    if(!xcb_connection_has_error(connection)){
        auto *reply=xcb_query_extension_reply(connection,xcb_query_extension(connection,5,"RANDR"),nullptr);
        if(reply && reply->present)randrEvent=reply->first_event;
        std::free(reply);
    }
    xcb_disconnect(connection);
    qApp->installNativeEventFilter(this);
    settle.setSingleShot(true);
    settle.setInterval(150);
    auto observe=[this](QScreen *screen){connect(screen,&QScreen::geometryChanged,this,[this]{changed();});};
    for(auto *screen:qApp->screens())observe(screen);
    connect(qApp,&QGuiApplication::screenAdded,this,[this,observe](QScreen *screen){observe(screen);changed();});
    connect(qApp,&QGuiApplication::screenRemoved,this,[this]{changed();});
    auto environment=QProcessEnvironment::systemEnvironment();environment.insert("LC_ALL","C");
    query.setProcessEnvironment(environment);
    connect(&settle,&QTimer::timeout,this,[this]{
        if(query.state()!=QProcess::NotRunning)return;
        pending=false;
        query.start(QStringLiteral("xrandr"),{"--current"});
    });
    connect(&query,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus status){
        const auto result=query.readAllStandardOutput();
        if(!pending && code==0 && status==QProcess::NormalExit)watch->setWiredOutput(activeOutput(result));
        if(pending)settle.start();
    });
    changed();
}
WiredProjection::~WiredProjection(){
    if(qApp)qApp->removeNativeEventFilter(this);
    query.disconnect(this);
}
void WiredProjection::changed(){pending=true;settle.start();}
bool WiredProjection::nativeEventFilter(const QByteArray &type,void *message,long *){
    if(randrEvent<0 || type!="xcb_generic_event_t")return false;
    const auto *event=static_cast<const xcb_generic_event_t*>(message);
    const int kind=(event->response_type & 0x7f)-randrEvent;
    if(kind==RRScreenChangeNotify || (kind==RRNotify && (event->pad0==RRNotify_CrtcChange ||
        event->pad0==RRNotify_OutputChange || event->pad0==RRNotify_ResourceChange)))changed();
    return false;
}
