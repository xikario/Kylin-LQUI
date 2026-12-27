#include "FileClipboard.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <sys/stat.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    int failures = 0;
    const auto check = [&failures](bool ok, const char *message) {
        if (ok) qInfo() << "PASS:" << message;
        else { ++failures; qCritical() << "FAIL:" << message; }
    };
    QTemporaryDir sourceRoot;
    if (!sourceRoot.isValid()) return 1;
    const QString root = sourceRoot.path();
    QString otherMount = qEnvironmentVariable("LQUI_TEST_OTHER_FILESYSTEM");
    if (otherMount.isEmpty()) otherMount = QStringLiteral("/dev/shm");
    QTemporaryDir destination(otherMount + "/lqui-move-test-XXXXXX");
    struct stat sourceStat {}, destinationStat {};
    if (!destination.isValid() || ::stat(QFile::encodeName(root).constData(), &sourceStat) != 0
        || ::stat(QFile::encodeName(destination.path()).constData(), &destinationStat) != 0
        || sourceStat.st_dev == destinationStat.st_dev) {
        qWarning() << "SKIP: a writable second filesystem is required (LQUI_TEST_OTHER_FILESYSTEM)";
        return 77;
    }
    const QString source = root + "/source";
    const QString protectedDir = source + "/protected";
    const QString target = destination.path() + "/copied";
    const QString gio = root + "/gio";
    const auto write = [](const QString &path, const QByteArray &data) {
        QFile f(path);
        return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
    };
    const auto matches = [](const QString &path, const QByteArray &data) {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) && f.readAll() == data;
    };
    // Force the application's cp/cleanup fallback, not a particular GIO backend.
    if (!QDir().mkpath(protectedDir) || !write(gio, "#!/bin/sh\nexit 1\n")
        || !QFile::setPermissions(gio, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)
        || !write(source + "/removable", "only complete copy will be at the destination")
        || !write(protectedDir + "/unremovable", "protected payload")
        || ::chmod(QFile::encodeName(protectedDir).constData(), 0500) != 0)
        return 1;
    if (::access(QFile::encodeName(protectedDir).constData(), W_OK) == 0) {
        ::chmod(QFile::encodeName(protectedDir).constData(), 0700);
        qWarning() << "SKIP: test must run without permission to bypass directory modes";
        return 77;
    }
    const QByteArray oldPath = qgetenv("PATH");
    qputenv("PATH", QFile::encodeName(root) + ':' + oldPath);
    const bool moved = FileClipboard::transferPath(source, target, true);
    qputenv("PATH", oldPath);
    check(!moved, "move reports the source cleanup failure");
    check(!QFileInfo::exists(source + "/removable"), "source cleanup was partial, not atomic");
    check(matches(protectedDir + "/unremovable", "protected payload"), "protected source file remains");
    check(matches(target + "/removable", "only complete copy will be at the destination"),
          "destination retains the file removed from the source");
    check(matches(target + "/protected/unremovable", "protected payload"),
          "destination retains the protected file too");
    // Let the temporary directory owners clean up both copies.
    ::chmod(QFile::encodeName(protectedDir).constData(), 0700);
    ::chmod(QFile::encodeName(target + "/protected").constData(), 0700);
    return failures ? 1 : 0;
}
