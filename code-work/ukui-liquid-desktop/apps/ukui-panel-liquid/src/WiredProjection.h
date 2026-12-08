#pragma once
#include <QAbstractNativeEventFilter>
#include <QObject>
#include <QProcess>
#include <QTimer>

namespace LquiEffects { class CastingWatch; }

class WiredProjection final : public QObject, public QAbstractNativeEventFilter {
public:
    explicit WiredProjection(LquiEffects::CastingWatch *watch);
    ~WiredProjection() override;
    bool nativeEventFilter(const QByteArray &type,void *message,long *) override;
    static QString activeOutput(const QByteArray &query);
private:
    void changed();
    LquiEffects::CastingWatch *watch;
    QProcess query;
    QTimer settle;
    int randrEvent=-1;
    bool pending=false;
};
