#include "ForecastCity.h"
#include <QFile>
#include <QRegularExpression>

namespace {
QString normalized(QString name){
    name=name.trimmed().toLower();
    for(const auto &suffix:QStringList{"壮族自治区","维吾尔自治区","回族自治区","特别行政区","自治区","省","市","区","县"}){
        if(name.size()>suffix.size()&&name.endsWith(suffix)){name.chop(suffix.size());break;}
    }
    return name;
}
}
ForecastCity ForecastCity::find(const QString &city){
    const QStringList parts=city.split('/');
    if(parts.size()>2)return {};
    const QString region=parts.size()==2?normalized(parts.first()):QString();
    const QString wanted=normalized(parts.last());
    if(wanted.isEmpty())return {};
    QFile file(":/weather/forecast-cities.tsv");
    if(!file.open(QIODevice::ReadOnly))return {};
    ForecastCity result;
    while(!file.atEnd()){
        auto line=file.readLine();
        if(line.startsWith('#'))continue;
        if(line.endsWith('\n'))line.chop(1);
        const auto fields=QString::fromUtf8(line).split('\t');
        if(fields.size()!=4 || (!region.isEmpty()&&normalized(fields[0])!=region))continue;
        const QString slug=fields[2].section('/',1).section('.',0,0).toLower();
        if(normalized(fields[1])!=wanted && slug!=wanted)continue;
        if(!result.path.isEmpty() && fields[2]!=result.path)return {{},{},true};
        result={fields[2],fields[3],false};
    }
    return result;
}
QUrl ForecastCity::forecastUrl(const QString &station){
    static const QRegularExpression code("^[A-Z0-9][0-9]{4}$");
    if(!code.match(station).hasMatch())return {};
    return QUrl("https://weather.cma.cn/web/weather/"+station+".html");
}
QString ForecastCity::stationFromPage(const QByteArray &html){
    static const QRegularExpression station(R"re(\bstationId\s*[:=]\s*['"]([A-Z0-9][0-9]{4})['"])re",
                                            QRegularExpression::CaseInsensitiveOption);
    return station.match(QString::fromUtf8(html)).captured(1).toUpper();
}
