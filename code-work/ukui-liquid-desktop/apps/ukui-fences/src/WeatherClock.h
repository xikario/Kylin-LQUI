#pragma once
#include <QDateTime>
#include <QColor>
#include <QPointer>
#include <QTimer>
#include <QRectF>
#include <QUrl>
class QNetworkAccessManager;
class QNetworkReply;
class QPainter;
struct ClockStyle {
    bool digital=false,weather=false;
    QString city;
    enum Details { Comfort, Wind, Tomorrow, NoDetails };
    Details details=Comfort;
    QString station;
    enum Digits { Classic, TwelveHour, Tiles };
    enum Dates { FollowCalendar, BothDates, CivilOnly, NoDates };
    Digits digits=Classic;
    Dates dates=FollowCalendar;
    Dates visibleDates(bool calendarShown) const {
        return dates==FollowCalendar ? (calendarShown?NoDates:(digital?BothDates:CivilOnly)) : dates;
    }
    static ClockStyle load();
    QSize minimumSize() const { return digital ? QSize(235,130) : QSize(220,250); }
    QSize rememberedSize() const;
    bool save() const;
};
struct WeatherReading {
    QString city,condition,temp,high,low;
    QDateTime at;
    QString feels,humidity,wind,direction,tomorrowLow,tomorrowHigh;
};
class WeatherClock final:public QObject{
    Q_OBJECT
public:
    explicit WeatherClock(QObject *parent);
    void configure(bool visible,const ClockStyle &options);
    const WeatherReading &data() const{return reading;}
    bool stale() const{return failed || (reading.at.isValid() && reading.at.secsTo(QDateTime::currentDateTimeUtc())>2700);}
    void openForecast(const ClockStyle &);
    static QRectF weatherArea(const QRectF &bounds);
    static bool decode(const QByteArray &,const QString &city,WeatherReading *);
    static void paint(QPainter &,const QRectF &,const QDateTime &,const ClockStyle &,const WeatherReading &,
                      bool stale,const QColor &ink,const QColor &muted,bool calendarShown=false);
signals:
    void changed();
    void forecastReady(const QUrl &);
    void forecastIssue(const QString &);
private:
    void fetch();
    QTimer timer;
    QNetworkAccessManager *network=nullptr;
    QPointer<QNetworkReply> pending,forecastLookup;
    QNetworkAccessManager *manager();
    QString city;
    WeatherReading reading;
    QDateTime next;
    bool active=false,failed=false;
};
