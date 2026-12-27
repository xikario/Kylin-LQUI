#include "TaskbarShortcut.h"
#include "DesktopEntryFile.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDirIterator>
#include <QFileInfo>
#include "../async-work/BackgroundTask.h"

namespace {
QString locateEntry(const QString &relative, const QStringList &directories)
{
    for (const auto &dir : directories) {
        const QString candidate = QDir(dir).filePath(relative);
        if (QFileInfo(candidate).isFile()) return candidate;
    }
    return {};
}

QString installedPath(const QFileInfo &file, const QStringList &directories)
{
    for (const QString &directory : directories) {
        const QString relative = QDir(directory).relativeFilePath(file.absoluteFilePath());
        if (!relative.startsWith("../") && !QDir::isAbsolutePath(relative))
            return locateEntry(relative, directories);
    }
    return {};
}

QString pinPath(const QString &path)
{
    const QFileInfo entry(path);
    if (!entry.isFile() || !TaskbarShortcut::isApplication(path))
        return {};

    const auto dirs = DesktopEntryFile::applicationDirs(false);
    const QString installed = installedPath(entry, dirs);
    if (!installed.isEmpty()) return installed;
    if (entry.isSymLink()) {
        const QString target = installedPath(QFileInfo(entry.symLinkTarget()), dirs);
        if (!target.isEmpty()) return target;
    }

    const DesktopEntryFile::Reader shortcut(path);
    const QString id = shortcut.value("X-UKUI-Desktop-ID").toString();
    if (QDir::isAbsolutePath(id)) {
        const QString target = installedPath(QFileInfo(id), dirs);
        if (TaskbarShortcut::isApplication(target)) return target;
    } else if (!id.isEmpty() && QFileInfo(id).fileName() == id) {
        const QString target = locateEntry(id, dirs);
        if (TaskbarShortcut::isApplication(target)) return target;
    }

    // A copied shortcut can have a different icon or display name. Preserve a
    // custom command, working directory or terminal setting as a separate pin.
    const QString named = locateEntry(entry.fileName(), dirs);
    if (!named.isEmpty()) {
        const DesktopEntryFile::Reader candidate(named);
        bool same = candidate.value("Type") == "Application";
        for (const char *key : {"Exec", "Path", "Terminal", "DBusActivatable"})
            same = same && candidate.value(key).toString() == shortcut.value(key).toString();
        if (same) return named;
    }

    // A plain renamed copy has no source ID. Only choose a unique installed
    // launcher with identical contents. Size filters avoid reading every file.
    QFile original(path);
    if (!original.open(QIODevice::ReadOnly)) return {};
    const QByteArray contents = original.readAll();
    QString match;
    for (const QString &directory : dirs) {
        QDirIterator files(directory, {"*.desktop"}, QDir::Files, QDirIterator::Subdirectories);
        while (files.hasNext()) {
            files.next();
            const QFileInfo candidate = files.fileInfo();
            if (!id.isEmpty() && QDir(directory).relativeFilePath(candidate.filePath()).replace('/', '-') == id)
                return locateEntry(QDir(directory).relativeFilePath(candidate.filePath()), dirs);
            if (candidate.size() != contents.size()) continue;
            QFile file(candidate.filePath());
            if (!file.open(QIODevice::ReadOnly) || file.readAll() != contents) continue;
            const QString target = installedPath(candidate, dirs);
            if (!match.isEmpty() && match != target) return entry.canonicalFilePath();
            match = target;
        }
    }
    return match.isEmpty() ? entry.canonicalFilePath() : match;
}

void callPanel(const QString &method, const QString &path, QObject *context,
               std::function<void(const QDBusPendingReply<bool> &)> finished)
{
    const QString service = QStringLiteral("com.ukui.panel.desktop");
    auto message = QDBusMessage::createMethodCall(service, "/", service, method);
    message << path;
    auto *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(message, 1500), context);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, context,
                     [finished](QDBusPendingCallWatcher *reply) {
        reply->deleteLater();
        finished(QDBusPendingReply<bool>(*reply));
    });
}
}

bool TaskbarShortcut::isApplication(const QString &path)
{
    return !path.isEmpty() && DesktopEntryFile::Reader(path).value("Type") == "Application";
}

void TaskbarShortcut::pin(const QString &path, QObject *context, std::function<void()> onError)
{
    // Resolving a renamed copy may need to inspect locally unpacked applications.
    const auto resolved = [context, onError](const QString &target) {
        if (target.isEmpty()) { if (onError) onError(); return; }
        callPanel("CheckIfExist", target, context, [target, context, onError](const QDBusPendingReply<bool> &check) {
            if (check.isError()) { if (onError) onError(); return; }
            if (check.value()) return;
            callPanel("AddToTaskbar", target, context, [onError](const QDBusPendingReply<bool> &added) {
                if (added.isError() || !added.value()) { if (onError) onError(); }
            });
        });
    };
    if (!BackgroundTask::run(context, [path] { return pinPath(path); }, resolved,
            [onError] { if (onError) onError(); })) {
        if (onError) onError();
    }
}
