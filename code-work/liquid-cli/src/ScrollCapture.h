#pragma once
#include "ScrollStitcher.h"
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QRect>
#include <QTimer>
#include <memory>

class QLabel;
class QScreen;
class QWidget;

class ScrollCapture final : public QObject {
    Q_OBJECT
public:
    ScrollCapture(QScreen *target,const QRect &selection,const QImage &first,QObject *parent);
    ~ScrollCapture() override;
signals:
    // A null image returns to the original editor with its annotations intact.
    void finished(QImage image,int addedAbove);
private:
    void poll();
    void sample();
    void ingest(const QImage &frame);
    void finish(bool accept);
    void deliver(bool accept);
    void stopWithMessage(const QString &message);
    void updatePreview();
    QPointer<QScreen> screen;
    const QRect area;
    ScrollStitcher stitch;
    std::unique_ptr<QWidget> controls,border;
    QLabel *hint=nullptr,*thumb=nullptr,*heightLabel=nullptr;
    QElapsedTimer elapsed;
    QTimer timer;
    QRect cornerTrigger;
    QImage liveSeed;
    qint64 visibleUntil=0,cleanAfter=200,missingSince=-1,lastRecovery=-1000;
    int quietFrames=0;
    bool overlaps=false,primed=false,unaligned=false,stopped=false,done=false;
};
