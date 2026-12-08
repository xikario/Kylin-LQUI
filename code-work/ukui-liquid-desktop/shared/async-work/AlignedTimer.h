#pragma once
#include <QTimer>
#include <chrono>

// Start whole-second polling periods on the same monotonic time grid. The
// initial interval may be short; subsequent intervals retain the requested rate.
class AlignedTimer final : public QTimer {
public:
    explicit AlignedTimer(QObject *parent=nullptr):QTimer(parent) {
        connect(this,&QTimer::timeout,this,[this]{
            if(interval()!=periodMs)setInterval(periodMs);
        });
    }
    void startAligned(int period) {
        if(isActive() && period==periodMs)return;
        periodMs=period;
        if(period<1000 || period%1000!=0){
            setTimerType(Qt::CoarseTimer);
            start(period);
            return;
        }
        using namespace std::chrono;
        const auto ms=duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
        const auto second=(ms+500)/1000;
        setTimerType(Qt::VeryCoarseTimer);
        start(period-int(second%(period/1000))*1000);
    }
private:
    int periodMs=0;
};
