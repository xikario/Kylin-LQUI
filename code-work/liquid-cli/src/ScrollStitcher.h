#pragma once
#include <QImage>
#include <QList>

// All offsets are physical image pixels relative to the initially selected viewport.
class ScrollStitcher {
public:
    enum Result { Unchanged, Extended, Revisited, NoOverlap, LimitReached };
    explicit ScrollStitcher(const QImage &first);
    Result add(const QImage &viewport);
    Result recover(const QImage &viewport);
    int height() const { return bottom-top; }
    int addedAbove() const { return -top; }
    QImage image() const;
    QImage preview(QSize bounds) const;
private:
    Result accept(const QImage &frame,const QImage &rows,double nextPosition);
    QList<QImage> strips;
    QImage lastFrame,lastAccepted,lastObserved,canvasRows,recoveryTried;
    QSize frameSize;
    double precisePosition=0.;
    int position=0,top=0,bottom=0;
    Result lastResult=Unchanged;
};
