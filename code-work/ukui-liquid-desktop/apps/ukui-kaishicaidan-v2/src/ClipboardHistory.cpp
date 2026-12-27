#include "ClipboardHistory.h"

#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QDataStream>
#include <QFile>
#include <QMimeData>
#include <QMutex>
#include <QProcess>
#include <QPixmap>
#include <QStandardPaths>
#include <QThread>
#include <QWaitCondition>
#include <algorithm>

namespace {
using Items = QList<ClipboardHistoryItem>;

void prepend(Items &items, ClipboardHistoryItem item)
{
    for (int i = 0; i < items.size(); ++i) {
        const auto &old = items.at(i);
        if (item.isImage() == old.isImage() && (item.isImage() ? item.image == old.image : item.text == old.text)) {
            items.move(i, 0);
            if (item.currentSession) items.first().currentSession = true;
            return;
        }
    }
    if (item.isImage()) {
        if (item.image.sizeInBytes() > ClipboardHistory::imageBudget) return;
        qint64 remaining = ClipboardHistory::imageBudget - item.image.sizeInBytes();
        for (auto it = items.begin(); it != items.end();) {
            if (it->isImage()) {
                remaining -= it->image.sizeInBytes();
                if (remaining < 0) {
                    it = items.erase(it);
                    continue;
                }
            }
            ++it;
        }
    }
    items.prepend(std::move(item));
    if (items.size() > ClipboardHistory::limit) items.removeLast();
}

void makeThumbnail(ClipboardHistoryItem &item)
{
    item.thumbnail = item.image.scaled(112, 70, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

struct Job {
    QString mode;
    quint64 generation;
    Items items;
};

int archiveJob(const Job &job, const QString &path, Items &restored)
{
    QFile script(":/clipboard/archive.py");
    if (!script.open(QIODevice::ReadOnly)) return 4;
    QProcess child;
    child.start("/usr/bin/python3", {"-I", "-c", QString::fromUtf8(script.readAll()), job.mode, path});
    if (!child.waitForStarted(3000)) return 4;
    for (auto it = job.items.crbegin(); it != job.items.crend(); ++it) {
        QByteArray data;
        if (it->isImage()) {
            QBuffer buffer(&data);
            buffer.open(QIODevice::WriteOnly);
            if (!it->image.save(&buffer, "PNG")) { child.kill(); child.waitForFinished(); return 4; }
        } else {
            data = it->text.toUtf8();
        }
        QByteArray header;
        QDataStream out(&header, QIODevice::WriteOnly);
        out << quint8(it->isImage()) << quint64(it->image.sizeInBytes()) << quint32(data.size());
        child.write(header);
        child.write(data);
    }
    child.closeWriteChannel();
    if (!child.waitForFinished(60000)) {
        child.kill();
        child.waitForFinished();
        return 4;
    }
    if (child.exitStatus() != QProcess::NormalExit) return 4;
    if (child.exitCode() || job.mode != "load") return child.exitCode();
    QByteArray bytes = child.readAllStandardOutput();
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);
    QDataStream in(&buffer);
    while (!in.atEnd()) {
        quint8 type;
        quint64 decoded;
        quint32 length;
        in >> type >> decoded >> length;
        if (in.status() != QDataStream::Ok || type > 1 || !length || length > buffer.bytesAvailable()
            || restored.size() >= ClipboardHistory::limit) return 3;
        const auto data = buffer.read(length);
        ClipboardHistoryItem item;
        item.currentSession = false;
        if (type) {
            if (!decoded || !item.image.loadFromData(data, "PNG")) return 3;
            makeThumbnail(item);
        } else {
            item.text = QString::fromUtf8(data);
        }
        restored.append(std::move(item)); // oldest first
    }
    return 0;
}
}

class ClipboardWorker final : public QThread {
public:
    explicit ClipboardWorker(ClipboardHistory *owner) : m_owner(owner),
        m_path(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
               + "/ukui-kaishicaidan-v2/clipboard/history.sqlite3") {}
    ~ClipboardWorker() override {
        { QMutexLocker lock(&m_mutex); m_stopping = true; m_work.wakeOne(); }
        wait(); // Finish accepted copies or deletions on a normal launcher restart.
    }
    void flush() {
        QMutexLocker lock(&m_mutex);
        while (m_busy || !m_jobs.isEmpty()) m_idle.wait(&m_mutex);
    }
    void enqueue(QString mode, quint64 generation, const ClipboardHistoryItem *item = nullptr) {
        QMutexLocker lock(&m_mutex);
        if (m_jobs.isEmpty() || !item || m_jobs.last().mode != mode || m_jobs.last().generation != generation)
            m_jobs.append({mode, generation, {}});
        if (item) prepend(m_jobs.last().items, *item);
        if (!isRunning()) start();
        m_work.wakeOne();
    }
protected:
    void run() override {
        bool writable = false;
        for (;;) {
            Job job;
            {
                QMutexLocker lock(&m_mutex);
                while (m_jobs.isEmpty() && !m_stopping) m_work.wait(&m_mutex);
                if (m_jobs.isEmpty()) return;
                job = m_jobs.takeFirst();
                m_busy = true;
            }
            if (job.mode != "put" || writable) {
                Items loaded;
                const int result = archiveJob(job, m_path, loaded);
                writable = !result && job.mode != "forget";
                QMetaObject::invokeMethod(m_owner, [owner=m_owner, mode=job.mode, gen=job.generation, result, loaded] {
                    owner->completed(mode, gen, result, loaded);
                }, Qt::QueuedConnection);
            }
            QMutexLocker lock(&m_mutex);
            m_busy = false;
            if (m_jobs.isEmpty()) m_idle.wakeAll();
        }
    }
private:
    ClipboardHistory *m_owner;
    const QString m_path;
    QMutex m_mutex;
    QWaitCondition m_work, m_idle;
    QList<Job> m_jobs;
    bool m_stopping = false;
    bool m_busy = false;
};

ClipboardHistory::ClipboardHistory(QObject *parent)
    : QObject(parent), m_settings(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
                                  + "/ukui-kaishicaidan-v2/settings.conf", QSettings::IniFormat),
      m_cleanup(m_settings.value("clipboard/cleanup").toString()),
      m_worker(new ClipboardWorker(this))
{
    m_retry.setSingleShot(true);
    m_retry.setInterval(30000);
    connect(&m_retry, &QTimer::timeout, this, [this] {
        if (!m_cleanup.isEmpty()) submit(m_cleanup);
        else if (persistent()) submit("load");
    });
    if (!m_cleanup.isEmpty()) submit(m_cleanup);
    else if (persistent()) submit("load");
    if (auto *clipboard = QApplication::clipboard()) {
        connect(clipboard, &QClipboard::dataChanged, this, [this] { capture(true); });
        if (!persistent()) capture(false);
    }
}

ClipboardHistory::~ClipboardHistory()
{
    // A completed clear can release copies made while deletion was running.
    m_worker->flush();
    QCoreApplication::sendPostedEvents(this, QEvent::MetaCall);
    m_retry.stop();
}

void ClipboardHistory::capture(bool newCopy)
{
    const auto *mime = QApplication::clipboard()->mimeData();
    if (!mime) return;
    if (mime->data(QStringLiteral("x-kde-passwordManagerHint")).trimmed().toLower() == "secret"
        || mime->hasFormat(QStringLiteral("application/x-nspasteboard-concealed")))
        return;
    ClipboardHistoryItem item;
    if (mime->hasImage()) {
        const QVariant data = mime->imageData();
        item.image = qvariant_cast<QImage>(data);
        if (item.image.isNull()) item.image = qvariant_cast<QPixmap>(data).toImage();
        if (item.image.isNull()) return;
        makeThumbnail(item);
    } else {
        item.text = mime->text().left(20000);
        if (item.text.trimmed().isEmpty()) return;
    }
    prepend(m_entries, item);
    if (newCopy && persistent() && m_canRecord && m_cleanup.isEmpty())
        m_worker->enqueue("put", m_generation, &item);
}

void ClipboardHistory::submit(const QString &mode)
{
    m_worker->enqueue(mode, m_generation);
}

void ClipboardHistory::setProtectedView(bool enabled)
{
    m_settings.setValue("clipboard/verify", enabled);
    m_settings.sync();
    emit stateChanged();
}

void ClipboardHistory::setPersistent(bool enabled)
{
    if (persistent() == enabled || removingKey()) return;
    ++m_generation;
    m_retry.stop();
    m_settings.setValue("clipboard/persistent", enabled);
    m_cleanup = enabled ? QString() : QStringLiteral("forget");
    m_settings.setValue("clipboard/cleanup", m_cleanup);
    m_settings.sync();
    m_canRecord = enabled;
    if (!enabled) {
        for (int i = m_entries.size()-1; i >= 0; --i)
            if (!m_entries.at(i).currentSession) m_entries.removeAt(i);
    }
    m_status = enabled ? tr("正在连接系统密钥环…") : tr("正在删除加密存档和密钥…");
    submit(enabled ? "load" : "forget");
    emit stateChanged();
}

void ClipboardHistory::clear()
{
    m_entries.clear();
    if (!persistent()) return;
    ++m_generation;
    m_retry.stop();
    m_cleanup = "clear";
    m_settings.setValue("clipboard/cleanup", m_cleanup);
    m_settings.sync();
    m_status = tr("正在清空加密存档…");
    submit(m_cleanup);
    emit stateChanged();
}

void ClipboardHistory::completed(const QString &mode, quint64 generation, int result, const Items &items)
{
    if (generation != m_generation) return;
    if (result) {
        m_canRecord = false;
        if (removingKey())
            m_status = tr("清理尚未完成，请确认密钥环已解锁、数据目录可写。将自动重试。");
        else if (m_cleanup == "clear")
            m_status = tr("清空尚未完成，请检查数据目录权限。将自动重试。");
        else if (result == 2)
            m_status = tr("等待系统密钥环解锁，仅本次会话可用。");
        else if (result == 3)
            m_status = tr("加密存档校验失败或密钥缺失，仅本次会话可用。");
        else
            m_status = tr("加密存档读写失败，仅本次会话可用。");
        m_retry.start();
    } else {
        if (mode == "load" && !items.isEmpty()) {
            const Items recent = m_entries;
            m_entries.clear();
            for (const auto &item : items) prepend(m_entries, item);
            for (auto it = recent.crbegin(); it != recent.crend(); ++it) prepend(m_entries, *it);
        }
        if (mode == "clear" || mode == "forget") {
            m_cleanup.clear();
            m_settings.remove("clipboard/cleanup");
            m_settings.sync();
        }
        m_canRecord = true;
        m_retry.stop();
        m_status = persistent() ? tr("已启用本机加密保存") : QString();
        if (mode == "clear") {
            submit("load");
            // Copies made after the clear request belong to the new archive.
            for (auto it = m_entries.crbegin(); it != m_entries.crend(); ++it)
                m_worker->enqueue("put", m_generation, &*it);
        }
    }
    emit stateChanged();
}
