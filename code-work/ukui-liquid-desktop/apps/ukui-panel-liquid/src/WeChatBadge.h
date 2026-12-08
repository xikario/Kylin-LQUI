#pragma once
#include <QObject>
#include <QThread>
#include <QTimer>
#include <QString>
#include <optional>

// Read only the count announced by the client's Chats navigation button.
class WeChatBadge final : public QObject {
    Q_OBJECT
public:
    WeChatBadge();
    ~WeChatBadge() override;
    void setRunning(bool);
    void resample(bool baselineOnly);
    bool available() const {return m_count.has_value();}
signals:
    void increased();
private:
    struct Reader;
    void sample();
    QThread m_thread;
    Reader *m_reader=nullptr;
    QTimer m_poll;
    QString m_control;
    std::optional<qulonglong> m_count;
    quint64 m_generation=0;
    bool m_busy=false;
};
