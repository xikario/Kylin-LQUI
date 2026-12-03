#pragma once

#include <QObject>
#include <QImage>
#include <QList>
#include <QSettings>
#include <QTimer>
#include <memory>

struct ClipboardHistoryItem {
    QString text;
    QImage image;
    QImage thumbnail;
    bool currentSession = true;
    bool isImage() const { return !image.isNull(); }
};

class ClipboardWorker;
class ClipboardHistory : public QObject {
    Q_OBJECT
public:
    explicit ClipboardHistory(QObject *parent);
    ~ClipboardHistory() override;
    static constexpr int limit = 100;
    static constexpr qint64 imageBudget = 256LL * 1024 * 1024;
    const QList<ClipboardHistoryItem> &entries() const { return m_entries; }
    bool persistent() const { return m_settings.value("clipboard/persistent", false).toBool(); }
    bool protectedView() const { return m_settings.value("clipboard/verify", false).toBool(); }
    bool removingKey() const { return m_cleanup == "forget"; }
    QString status() const { return m_status; }
    void setPersistent(bool enabled);
    void setProtectedView(bool enabled);
    void clear();
signals:
    void stateChanged();
private:
    friend class ClipboardWorker;
    void capture(bool newCopy);
    void submit(const QString &mode);
    void completed(const QString &mode, quint64 generation, int result, const QList<ClipboardHistoryItem> &items);
    QSettings m_settings;
    QList<ClipboardHistoryItem> m_entries;
    QString m_status, m_cleanup;
    quint64 m_generation = 0;
    bool m_canRecord = true;
    QTimer m_retry;
    std::unique_ptr<ClipboardWorker> m_worker;
};
