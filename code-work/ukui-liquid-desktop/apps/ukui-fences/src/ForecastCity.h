#pragma once
#include <QString>
#include <QUrl>

struct ForecastCity {
    QString path;
    QString station;
    bool ambiguous=false;
    static ForecastCity find(const QString &city);
    static QString stationFromPage(const QByteArray &html);
    static QUrl forecastUrl(const QString &station);
};
