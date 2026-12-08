#pragma once
#include "EffectsPolicy.h"
#include "../async-work/AlignedTimer.h"
#include <QSet>
#include <QSocketNotifier>

namespace LquiEffects {
inline QStringList castingApps(){
    return QSettings(path(),QSettings::IniFormat)
        .value("effects/castingApps",QStringList{"ExceedShare"}).toStringList();
}

class CastingWatch final : public QObject {
public:
    explicit CastingWatch(QObject *parent,int fallbackMs=5000);
    ~CastingWatch() override;
    void scanNow();
    void setWiredOutput(const QString &output);
    bool polling() const {return fallback.isActive();}
private:
    void configure();
    void watchFiles();
    void fileEvents();
    void reconcileWatches();
    bool connectProcesses();
    void processEvents();
    void closeSource(QSocketNotifier *&source);
    void matched(int pid,const QString &name);
    QString match(int pid) const;
    QStringList apps;
    QSet<QString> names,files;
    bool needsNameEvents=false;
    QHash<int,QString> watchedFiles;
    QSocketNotifier *fileSource=nullptr,*processSource=nullptr,*exitSource=nullptr;
    QTimer settle,ack;
    AlignedTimer fallback;
    int fallbackMs, activePid=0;
    bool allLocated=false, processReady=false, connectorRejected=false;
    void publish();
    QString activeName,wiredOutput;
};
}
