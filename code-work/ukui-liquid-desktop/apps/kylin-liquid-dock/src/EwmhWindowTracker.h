#pragma once
#include "EwmhWindowFilter.h"
#include <QAbstractNativeEventFilter>
#include <QIcon>
#include <QObject>
#include <QHash>

class EwmhWindowTracker final : public QObject, public QAbstractNativeEventFilter {
    Q_OBJECT
public:
    explicit EwmhWindowTracker(QObject *parent = nullptr);
    ~EwmhWindowTracker() override;
    QVector<EwmhTaskGroup> groups() const { return groups_; }
    QVector<EwmhWindowInfo> windows() const { return windows_; }
    QIcon iconFor(quint32 window) const { return icons_.value(window); }
    void refresh();
    void activate(quint32 window);
    void minimize(quint32 window);
    void closeWindow(quint32 window);
    void toggleGroup(const EwmhTaskGroup &group);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    bool nativeEventFilter(const QByteArray &eventType, void *message, long *result) override;
#else
    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override;
#endif
signals:
    void changed();

private:
    struct Atoms {
        quint32 netClientList = 0, netActive = 0, netState = 0, netType = 0, netName = 0;
        quint32 netIcon = 0, utf8 = 0, wmChangeState = 0, netClose = 0, wmState = 0;
        quint32 skipTaskbar = 0, hidden = 0, demandsAttention = 0;
        quint32 typeDock = 0, typeDesktop = 0, typeSplash = 0;
        quint32 typeNotification = 0, typeDialog = 0, typeUtility = 0, typeNormal = 0;
        quint32 typeToolbar = 0, typeMenu = 0, wmHints = 0, wmTransient = 0;
    };
    quint32 intern(const char *name);
    QByteArray property(quint32 window, quint32 atom, quint32 type, uint32_t limit) const;
    QVector<quint32> cardinals(quint32 window, quint32 atom, uint32_t limit) const;
    QVector<quint32> windowsOf(quint32 window, quint32 atom, uint32_t limit) const;
    QVector<quint32> atomsOf(quint32 window, quint32 atom, uint32_t limit) const;
    EwmhWindowType classify(const QVector<quint32> &types) const;
    EwmhWindowState readState(quint32 window) const;
    QString readTitle(quint32 window) const;
    QIcon readIcon(quint32 window, const QString &wmClass) const;
    void sendClient(quint32 destination, quint32 type, quint32 a, quint32 b = 0, quint32 c = 0);
    void *connection_ = nullptr;
    quint32 root_ = 0;
    Atoms atoms_;
    QVector<EwmhWindowInfo> windows_;
    QVector<EwmhTaskGroup> groups_;
    QHash<quint32, QIcon> icons_;
};
