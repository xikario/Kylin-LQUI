#pragma once
#include <QObject>
#include <QElapsedTimer>
#include <QString>
#include <optional>

class QDBusMessage;

class LanxinTray final : public QObject {
    Q_OBJECT
public:
    explicit LanxinTray(QObject *parent=nullptr);
    bool hasExporter() const { return !m_owner.isEmpty(); }
signals:
    void reminder();
    void exporterGone();
private slots:
    void newIcon(const QDBusMessage &signal);
private:
    void reset();
    QString m_owner;
    QElapsedTimer m_lastIcon;
    std::optional<bool> m_previousBlank;
    quint64 m_serial=0;
    bool m_reported=false;
};
