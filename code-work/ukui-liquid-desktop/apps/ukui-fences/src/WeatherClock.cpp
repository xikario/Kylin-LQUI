#include "WeatherClock.h"
#include "ForecastCity.h"
#include "LunarCalendar.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QIcon>
#include <QPainterPath>
#include <QPixmapCache>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QUrlQuery>

ClockStyle ClockStyle::load(){
    QSettings s;ClockStyle o{s.value("desklets/clock/face","analog")=="digital",
        s.value("desklets/clock/weatherEnabled",false).toBool(),s.value("desklets/clock/city").toString().trimmed()};
    o.digits=Digits(qBound(0,s.value("desklets/clock/digits",int(Classic)).toInt(),int(Tiles)));
    o.dates=Dates(qBound(0,s.value("desklets/clock/dates",int(FollowCalendar)).toInt(),int(NoDates)));
    o.details=Details(qBound(0,s.value("desklets/clock/weatherDetails",int(Comfort)).toInt(),int(NoDetails)));
    o.station=s.value("desklets/clock/forecastStation").toString().trimmed().toUpper();
    return o;
}
static QString faceSizeKey(bool digital){
    return digital ? QStringLiteral("desklets/clock/digitalSize") : QStringLiteral("desklets/clock/analogSize");
}
QSize ClockStyle::rememberedSize() const{
    const QSize size=QSettings().value(faceSizeKey(digital)).toSize();
    return size.isEmpty() ? (digital ? QSize(310,144) : minimumSize()) : size;
}
bool ClockStyle::save() const{
    QSettings s;
    const bool wasDigital=s.value("desklets/clock/face","analog")=="digital";
    if(digital!=wasDigital){
        auto geometry=s.value("desklets/clock/geometry").toRect();
        if(geometry.isValid()){
            // Geometry belongs to the active face, including when the widget is closed.
            s.setValue(faceSizeKey(wasDigital),geometry.size());
            geometry.setSize(rememberedSize());
            s.setValue("desklets/clock/geometry",geometry);
        }
    }
    s.setValue("desklets/clock/digits",int(digits));s.setValue("desklets/clock/dates",int(dates));
    s.setValue("desklets/clock/weatherDetails",int(details));s.setValue("desklets/clock/forecastStation",station);
    s.setValue("desklets/clock/face",digital?"digital":"analog");
    s.setValue("desklets/clock/weatherEnabled",weather);s.setValue("desklets/clock/city",city.trimmed());s.sync();
    return s.status()==QSettings::NoError;
}
WeatherClock::WeatherClock(QObject *p):QObject(p){
    timer.setSingleShot(true);timer.setTimerType(Qt::VeryCoarseTimer);connect(&timer,&QTimer::timeout,this,&WeatherClock::fetch);
}
void WeatherClock::configure(bool visible,const ClockStyle &o){
    const bool enable=visible&&o.digital&&o.weather&&!o.city.isEmpty();
    if(forecastLookup && (!enable || city!=o.city || !o.station.isEmpty())){
        auto *reply=forecastLookup.data();forecastLookup.clear();reply->abort();
    }
    if(enable==active && city==o.city)return;
    timer.stop();
    if(pending){auto *reply=pending.data();pending.clear();reply->abort();}
    if(city!=o.city){
        city=o.city;next={};reading={};failed=false;
        QSettings s;const auto cached=s.value("desklets/clock/lastWeather").toMap();
        if(cached.value("city").toString()==city && !city.isEmpty()){
            reading={city,cached["condition"].toString(),cached["temp"].toString(),cached["high"].toString(),cached["low"].toString(),cached["at"].toDateTime(),cached["feels"].toString(),
                     cached["humidity"].toString(),cached["wind"].toString(),cached["direction"].toString(),
                     cached["tomorrowLow"].toString(),cached["tomorrowHigh"].toString()};
            next=reading.at.addSecs(1800);
        }
    }
    active=enable;
    if(active){const auto ms=QDateTime::currentDateTimeUtc().msecsTo(next);
        if(!next.isValid() || ms<=0)fetch();else timer.start(int(qMin<qint64>(ms,1800000)));}
}
bool WeatherClock::decode(const QByteArray &data,const QString &city,WeatherReading *out){
    const auto obj=QJsonDocument::fromJson(data).object();
    const auto current=obj["current_condition"].toArray().at(0).toObject();
    bool ok=false;const int t=current["temp_C"].toVariant().toInt(&ok);
    if(!ok || t < -100 || t > 80)return false;
    QString condition=current["lang_zh-cn"].toArray().at(0).toObject()["value"].toString().trimmed();
    if(condition.isEmpty())condition=current["weatherDesc"].toArray().at(0).toObject()["value"].toString().trimmed();
    const auto day=obj["weather"].toArray().at(0).toObject();
    auto number=[](const QJsonValue &v,int low,int high){
        bool valid=false;const int n=v.toVariant().toInt(&valid);
        return valid&&n>=low&&n<=high?QString::number(n):QString();
    };
    const auto tomorrow=obj["weather"].toArray().at(1).toObject();
    *out={city,condition,QString::number(t),day["maxtempC"].toVariant().toString(),day["mintempC"].toVariant().toString(),QDateTime::currentDateTimeUtc(),
          number(current["FeelsLikeC"],-110,90),number(current["humidity"],0,100),
          number(current["windspeedKmph"],0,500),current["winddir16Point"].toString(),
          number(tomorrow["mintempC"],-100,80),number(tomorrow["maxtempC"],-100,80)};
    return true;
}
QNetworkAccessManager *WeatherClock::manager(){
    if(!network)network=new QNetworkAccessManager(this);
    return network;
}
void WeatherClock::openForecast(const ClockStyle &o){
    if(!active || !o.weather || !o.digital || o.city!=city || forecastLookup)return;
    auto direct=ForecastCity::forecastUrl(o.station);
    if(direct.isValid() && !direct.isEmpty()){emit forecastReady(direct);return;}
    const auto entry=ForecastCity::find(city);
    if(entry.path.isEmpty()){
        emit forecastIssue(entry.ambiguous?"同名城市，请在统一设置中填写“省份/城市”。":"未找到该城市，请在统一设置中核对城市或填写预报站号。");
        return;
    }
    const QString key="desklets/clock/forecastStations/"+entry.path;
    direct=ForecastCity::forecastUrl(entry.station.isEmpty()?QSettings().value(key).toString():entry.station);
    if(!direct.isEmpty()){emit forecastReady(direct);return;}

    // The official directory gives a city-specific NMC URL. Resolve its CMA
    // station number once, on explicit navigation, using the existing manager.
    const QUrl cityPage("https://www.nmc.cn/publish/forecast/"+entry.path);
    QNetworkRequest request(cityPage);
    auto *reply=manager()->get(request);forecastLookup=reply;
    QTimer::singleShot(5000,reply,[reply]{if(reply->isRunning())reply->abort();});
    connect(reply,&QIODevice::readyRead,reply,[reply]{if(reply->bytesAvailable()>512*1024)reply->abort();});
    connect(reply,&QNetworkReply::finished,this,[this,reply,key,cityPage]{
        reply->deleteLater();if(forecastLookup!=reply)return;
        forecastLookup.clear();
        const auto code=reply->error()==QNetworkReply::NoError?ForecastCity::stationFromPage(reply->readAll()):QString();
        const auto url=ForecastCity::forecastUrl(code);
        if(!url.isEmpty())QSettings().setValue(key,code);
        emit forecastReady(url.isEmpty()?cityPage:url);
    });
}
void WeatherClock::fetch(){
    if(!active||pending)return;
    QUrl url("https://wttr.in");const auto names=city.split('/');
    const QString place=names.size()==2?names.last().trimmed()+","+names.first().trimmed()+",China":city;
    url.setPath("/"+place);
    QUrlQuery query;query.addQueryItem("format","j1");query.addQueryItem("lang","zh-cn");url.setQuery(query);
    QNetworkRequest req(url);req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setRawHeader("Accept-Language","zh-CN");req.setHeader(QNetworkRequest::UserAgentHeader,"curl/8");
    next=QDateTime::currentDateTimeUtc().addSecs(60); // damp repeated hide/show while the first request is pending
    auto *reply=manager()->get(req);pending=reply;const QString requested=city;
    QTimer::singleShot(15000,reply,[reply]{if(reply->isRunning())reply->abort();});
    connect(reply,&QNetworkReply::finished,this,[this,reply,requested]{
        reply->deleteLater();if(reply!=pending || !active || city!=requested)return;pending.clear();
        WeatherReading result;failed=reply->error()!=QNetworkReply::NoError || !decode(reply->readAll(),city,&result);
        if(!failed){reading=result;QSettings().setValue("desklets/clock/lastWeather",QVariantMap{
            {"city",city},{"condition",reading.condition},{"temp",reading.temp},{"high",reading.high},{"low",reading.low},{"at",reading.at},
            {"feels",reading.feels},{"humidity",reading.humidity},{"wind",reading.wind},{"direction",reading.direction},
            {"tomorrowLow",reading.tomorrowLow},{"tomorrowHigh",reading.tomorrowHigh}});}
        const int seconds=failed?600:1800;next=QDateTime::currentDateTimeUtc().addSecs(seconds);timer.start(seconds*1000);emit changed();
    });
}
namespace {
QString displayCondition(const QString &source){
    const auto key=source.trimmed().toLower();
    if(key.contains("haze")||key.contains("smok"))return "霾";
    if(key.contains("thunder")||key.contains("storm"))return "雷雨";
    if(key.contains("sleet"))return "雨夹雪";
    if(key.contains("snow")||key.contains("blizzard"))return "雪";
    if(key.contains("heavy rain"))return "大雨";
    if(key.contains("shower"))return "阵雨";
    if(key.contains("light rain")||key.contains("drizzle"))return "小雨";
    if(key.contains("rain"))return "雨";
    if(key.contains("cloud"))return "多云";
    if(key.contains("overcast"))return "阴";
    if(key.contains("fog")||key.contains("mist"))return "雾";
    if(key.contains("sunny")||key=="clear")return "晴";
    return source.trimmed();
}
QString weatherIconName(const QString &condition){
    if(condition.contains("雷"))return "weather-storm";
    if(condition.contains("雪"))return "weather-snow";
    if(condition.contains("雨"))return "weather-showers";
    if(condition.contains("霾")||condition.contains("雾"))return "weather-fog";
    if(condition.contains("云"))return "weather-few-clouds";
    if(condition.contains("阴"))return "weather-overcast";
    if(condition.contains("晴"))return "weather-clear";
    return {};
}

// Draw in a 24-unit square. The theme and vector paths share the same DPR cache.
void drawWeatherSymbol(QPainter &p,const QString &name,const QColor &ink){
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(ink,1.55,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    if(name=="weather-clear" || name=="weather-few-clouds"){
        p.save();
        if(name=="weather-few-clouds"){p.translate(1,-1);p.scale(.64,.64);}
        p.drawEllipse(QPointF(12,12),4.4,4.4);
        p.translate(12,12);
        for(int i=0;i<8;++i){p.drawLine(QLineF(0,-7,0,-9.2));p.rotate(45);}
        p.restore();
        if(name=="weather-clear")return;
    }
    if(name=="weather-fog"){
        p.drawLine(QLineF(4,7,17,7));p.drawLine(QLineF(7,12,21,12));p.drawLine(QLineF(3,17,16,17));
        return;
    }
    p.save();
    if(name=="weather-overcast" || name=="weather-few-clouds")p.translate(0,3);
    QPainterPath cloud(QPointF(6,14));
    cloud.cubicTo(1,14,1,7,6.4,7.3);
    cloud.cubicTo(8.6,.5,16.8,2.3,17.4,7.4);
    cloud.cubicTo(23.6,7.3,23.6,14,18,14);
    cloud.closeSubpath();
    p.drawPath(cloud);
    p.restore();
    if(name=="weather-showers"){
        for(int x:{8,13,18})p.drawLine(QLineF(x,17,x-2,21));
    }else if(name=="weather-storm"){
        QPainterPath bolt(QPointF(13,14));bolt.lineTo(9,18.5);bolt.lineTo(13.5,18.5);bolt.lineTo(10.5,22);
        p.drawPath(bolt);
    }else if(name=="weather-snow"){
        p.translate(12,19);
        for(int i=0;i<3;++i){p.drawLine(QLineF(0,-3,0,3));p.rotate(60);}
    }
}
QPixmap weatherPixmap(const QString &name,const QColor &ink,qreal dpr){
    if(name.isEmpty())return {};
    const int pixels=qMax(1,qRound(23*dpr));
    const QString key=QStringLiteral("lqui-weather:%1:%2:%3:%4")
        .arg(QIcon::themeName(),name).arg(pixels).arg(ink.rgba());
    QPixmap pix;
    if(QPixmapCache::find(key,&pix))return pix;
    pix=QIcon::fromTheme(name).pixmap(pixels,pixels);
    if(pix.isNull()){
        pix=QPixmap(pixels,pixels);pix.fill(Qt::transparent);
        QPainter painter(&pix);
        painter.scale(pixels/24.,pixels/24.);
        drawWeatherSymbol(painter,name,ink);
    }
    QPixmapCache::insert(key,pix);
    return pix;
}
}
QRectF WeatherClock::weatherArea(const QRectF &bounds){
    const qreal right=qBound(74,qRound(bounds.width())*36/100,148);
    return QRectF(bounds.right()-right,bounds.top(),right,bounds.height());
}
static QString detailText(ClockStyle::Details mode,const WeatherReading &w){
    QStringList pieces;
    if(mode==ClockStyle::Comfort){
        if(!w.feels.isEmpty())pieces<<"体感 "+w.feels+"°";
        if(!w.humidity.isEmpty())pieces<<"湿度 "+w.humidity+"%";
    }else if(mode==ClockStyle::Wind && !w.wind.isEmpty()){
        static const QStringList compass={"N","NNE","NE","ENE","E","ESE","SE","SSE","S","SSW","SW","WSW","W","WNW","NW","NNW"};
        static const QStringList zh={"北","北偏东","东北","东偏北","东","东偏南","东南","南偏东","南","南偏西","西南","西偏南","西","西偏北","西北","北偏西"};
        const int i=compass.indexOf(w.direction.toUpper());
        pieces<<(i<0?QString("风速"):zh[i]+"风");pieces<<w.wind+" km/h";
    }else if(mode==ClockStyle::Tomorrow && !w.tomorrowLow.isEmpty() && !w.tomorrowHigh.isEmpty()){
        pieces<<"明日 "+w.tomorrowLow+"° – "+w.tomorrowHigh+"°";
    }
    if(pieces.isEmpty()){
        bool ok1=false,ok2=false;int low=w.low.toInt(&ok1),high=w.high.toInt(&ok2);
        if(ok1 && ok2 && high>=low)pieces<<"今日温差 "+QString::number(high-low)+"°";
    }
    return pieces.join("    ");
}
void WeatherClock::paint(QPainter &p,const QRectF &bounds,const QDateTime &now,const ClockStyle &o,
                         const WeatherReading &w,bool stale,const QColor &ink,const QColor &muted,bool calendarShown){
    p.save();
    p.translate(bounds.topLeft());
    p.setRenderHint(QPainter::TextAntialiasing);
    const int width=qRound(bounds.width()),full=qRound(bounds.height());
    const int footer=o.weather && o.details!=ClockStyle::NoDetails ? (full>=110?29:21) : 0;
    const int height=full-footer;
    const int right=o.weather ? qRound(weatherArea(bounds).width()) : 0;
    const int left=width-right-(o.weather?8:0);
    auto line=[&](int x,int y,int width,int height,const QString &str,int px,QColor color,int weight,Qt::Alignment align){
        QFont f=p.font();f.setPixelSize(px);f.setWeight(weight);
        p.setFont(f);p.setPen(color);
        p.drawText(QRect(x,y,width,height),align|Qt::AlignVCenter,QFontMetrics(f).elidedText(str,Qt::ElideRight,width));
    };
    const auto dates=o.visibleDates(calendarShown);
    // With the calendar beside the clock, give the time the full column.
    const bool solo=!o.weather && dates==ClockStyle::NoDates;
    const int dateHeight=dates==ClockStyle::BothDates?34:dates==ClockStyle::CivilOnly?18:0;
    const int available=qMax(24,height-dateHeight-4);
    const bool twelve=o.digits==ClockStyle::TwelveHour;
    const int periodWidth=twelve?30:0;
    const int timeWidth=left-periodWidth;
    int timeSize=qBound(24,qMin(left/3,available*3/4),solo?76:60);
    const auto clock=now.time();
    const QString time=twelve?QString("%1:%2").arg((clock.hour()+11)%12+1).arg(clock.minute(),2,10,QChar('0')):clock.toString("HH:mm");
    QFont digits=p.font();
    digits.setWeight(twelve || solo ? QFont::Light : QFont::Medium);
    digits.setPixelSize(timeSize);
    const qreal measured=QFontMetricsF(digits).horizontalAdvance(time);
    if(measured>timeWidth)timeSize=qMax(16,int(timeSize*timeWidth/measured));
    digits.setPixelSize(timeSize);
    const int timeHeight=qMin(available,timeSize+10);
    const int top=qMax(0,(height-timeHeight-dateHeight)/2);
    if(o.digits==ClockStyle::Tiles){
        const int gap=5,tileWidth=qMin((left-gap)/2,timeHeight+6);
        QColor tile=ink;tile.setAlpha(27);QColor edge=ink;edge.setAlpha(58);
        p.setRenderHint(QPainter::Antialiasing);
        const QStringList parts={time.left(2),time.right(2)};
        for(int i=0;i<2;++i){
            const int x=(solo?(left-2*tileWidth-gap)/2:0)+i*(tileWidth+gap);p.setPen(edge);p.setBrush(tile);
            p.drawRoundedRect(QRectF(x+.5,top+.5,tileWidth-1,timeHeight-1),8,8);
            line(x,top,tileWidth,timeHeight,parts[i],qMin(timeSize,tileWidth*2/3),ink,QFont::DemiBold,Qt::AlignCenter);
        }
    }else{
        const int advance=qRound(QFontMetricsF(digits).horizontalAdvance(time));
        const int origin=solo?qMax(0,(timeWidth-advance)/2):0;
        line(origin,top,timeWidth-origin,timeHeight,time,timeSize,ink,digits.weight(),Qt::AlignLeft);
        if(twelve){
            const int x=qMin(timeWidth,origin+advance+4);
            line(x,top+timeHeight/2-2,periodWidth,18,clock.hour()<12?"上午":"下午",11,muted,QFont::Medium,Qt::AlignLeft);
        }
    }
    if(dates!=ClockStyle::NoDates){
        const QString date=now.date().toString("M月d日")+"  "+QLocale(QLocale::Chinese).toString(now.date(),"ddd");
        line(2,top+timeHeight,left-2,18,date,12,ink,QFont::Normal,Qt::AlignLeft);
        if(dates==ClockStyle::BothDates)
            line(2,top+timeHeight+18,left-2,16,LunarCalendar::describe(now.date()),10,muted,QFont::Normal,Qt::AlignLeft);
    }
    if(o.weather){
        const int x=width-right,weatherTop=qMax(0,(height-81)/2);
        const bool shortCard=height<81;
        const QString condition=displayCondition(w.condition);
        const QString range=w.high.isEmpty()||w.low.isEmpty()?QString():w.low+"° – "+w.high+"°";
        const QPixmap icon=right>=82?weatherPixmap(weatherIconName(condition),ink,p.device()->devicePixelRatioF()):QPixmap();
        const int iconWidth=icon.isNull()?0:28;
        line(x,weatherTop,right,17,o.city.section('/',-1)+"  ↗",13,muted,QFont::Medium,Qt::AlignLeft);
        if(iconWidth)p.drawPixmap(QRect(x,weatherTop+21,23,23),icon);
        const QString temp=w.temp.isEmpty()?QStringLiteral("—"):w.temp+"°";
        QFont tempFont=p.font();tempFont.setPixelSize(30);tempFont.setWeight(QFont::Medium);
        const int room=right-iconWidth;
        const int tempSize=qMin(30,30*room/qMax(1,QFontMetrics(tempFont).horizontalAdvance(temp)));
        line(x+iconWidth,weatherTop+16,room,34,temp,tempSize,ink,QFont::Medium,Qt::AlignLeft);
        line(x,weatherTop+(shortCard?46:49),right,16,w.temp.isEmpty()?(stale?"暂不可用":"等待更新"):condition,12,ink,QFont::Medium,Qt::AlignLeft);
        if(!shortCard)line(x,weatherTop+65,right,16,!footer&&stale&&w.at.isValid()?w.at.toLocalTime().toString("HH:mm")+" 缓存":range,11,muted,QFont::Normal,Qt::AlignLeft);
    }
    if(footer){
        QColor rule=muted;rule.setAlpha(55);p.setPen(rule);p.drawLine(0,height+1,width,height+1);
        const QString stamp=w.at.isValid()?w.at.toLocalTime().toString("HH:mm")+(stale?" 缓存":" 更新"):QString();
        const int timeWidth=stamp.isEmpty()?0:65;
        line(1,height+3,width-timeWidth-4,footer-3,detailText(o.details,w),11,ink,QFont::Medium,Qt::AlignLeft);
        if(timeWidth)line(width-timeWidth,height+3,timeWidth,footer-3,stamp,10,muted,QFont::Normal,Qt::AlignRight);
    }
    p.restore();
}
