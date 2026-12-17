#pragma once
#include "IcoImage.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QMap>
#include <QPixmap>
#include <QSize>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <QVector>

struct PinnedApp {
    QString desktopPath;
    QString id;
    QString name;
    QString iconName;
    QString exec;
    QString startupWmClass;
};

inline QString desktopBasename(const QString &path)
{
    return QFileInfo(path).completeBaseName().toLower();
}

inline QString decodeDesktopValue(const QString &value)
{
    QString result;
    for (int i = 0; i < value.size(); ++i) {
        if (value[i] == QLatin1Char('\\') && i + 1 < value.size()) {
            const QChar c = value[++i];
            if (c == QLatin1Char('n'))
                result += QLatin1Char('\n');
            else if (c == QLatin1Char('s'))
                result += QLatin1Char(' ');
            else
                result += c;
        } else {
            result += value[i];
        }
    }
    return result;
}

inline QMap<QString, QString> parseDesktopEntry(const QString &path)
{
    QMap<QString, QString> result;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024)
        return result;
    bool main = false;
    const auto lines = file.readAll().split('\n');
    for (const QByteArray &bytes : lines) {
        const QString line = QString::fromUtf8(bytes).trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        if (line.startsWith(QLatin1Char('['))) {
            main = line == QLatin1String("[Desktop Entry]");
            continue;
        }
        const int equal = line.indexOf(QLatin1Char('='));
        if (main && equal > 0)
            result.insert(line.left(equal).trimmed(), decodeDesktopValue(line.mid(equal + 1)));
    }
    return result;
}

inline QString stripDesktopFieldCodes(QString exec)
{
    exec.replace(QRegularExpression(QStringLiteral("%[fFuUdDnNickvm]")), QString());
    exec.replace(QStringLiteral("%%"), QStringLiteral("%"));
    return exec.simplified();
}

inline QString desktopLocalizedName(const QMap<QString, QString> &entry)
{
    const QString zh = entry.value(QStringLiteral("Name[zh_CN]"));
    return zh.isEmpty() ? entry.value(QStringLiteral("Name")) : zh;
}

inline PinnedApp pinnedFromDesktop(const QString &path)
{
    PinnedApp app;
    app.desktopPath = path;
    app.id = desktopBasename(path);
    const auto entry = parseDesktopEntry(path);
    app.name = desktopLocalizedName(entry);
    app.iconName = entry.value(QStringLiteral("Icon"));
    app.exec = stripDesktopFieldCodes(entry.value(QStringLiteral("Exec")));
    app.startupWmClass = entry.value(QStringLiteral("StartupWMClass"));
    if (app.name.isEmpty())
        app.name = app.id;
    return app;
}

inline QVector<PinnedApp> loadPinnedApps(QSettings &settings)
{
    QVector<PinnedApp> apps;
    settings.beginGroup(QStringLiteral("taskbar"));
    const int count = settings.beginReadArray(QStringLiteral("apps"));
    for (int i = 0; i < count; ++i) {
        settings.setArrayIndex(i);
        const QString path = settings.value(QStringLiteral("desktop")).toString();
        if (path.isEmpty() || !QFileInfo::exists(path))
            continue;
        apps.append(pinnedFromDesktop(path));
    }
    settings.endArray();
    settings.endGroup();
    return apps;
}

inline QString normalizeMatchToken(QString value)
{
    value = value.toLower().trimmed();
    value.remove(QRegularExpression(QStringLiteral("[^a-z0-9]+")));
    return value;
}

inline bool tokensMatch(const QString &a, const QString &b)
{
    const QString left = normalizeMatchToken(a);
    const QString right = normalizeMatchToken(b);
    if (left.isEmpty() || right.isEmpty())
        return false;
    return left == right;
}

inline bool isGenericClassToken(const QString &token)
{
    const QString t = token.toLower();
    static const QStringList generic{QStringLiteral("com"), QStringLiteral("org"), QStringLiteral("net"),
                                     QStringLiteral("cn"),  QStringLiteral("io"),  QStringLiteral("www"),
                                     QStringLiteral("app"), QStringLiteral("exe"), QStringLiteral("qt"),
                                     QStringLiteral("wine"), QStringLiteral("java"), QStringLiteral("electron"),
                                     QStringLiteral("desktop")};
    return t.size() < 3 || generic.contains(t);
}

inline QString lastDnsComponent(const QString &value)
{
    const int dot = value.lastIndexOf(QLatin1Char('.'));
    return dot < 0 ? value : value.mid(dot + 1);
}

inline bool strongTokensMatch(const QString &a, const QString &b)
{
    const QString left = normalizeMatchToken(a);
    const QString right = normalizeMatchToken(b);
    if (left.isEmpty() || right.isEmpty() || isGenericClassToken(left) || isGenericClassToken(right))
        return false;
    if (left == right)
        return true;
    const QString shorter = left.size() <= right.size() ? left : right;
    const QString longer = left.size() <= right.size() ? right : left;
    return shorter.size() >= 5 && longer.contains(shorter);
}

inline bool iconLooksLoaded(const QIcon &icon)
{
    if (icon.isNull())
        return false;
    const QPixmap pix = icon.pixmap(QSize(32, 32));
    return !pix.isNull() && !pix.toImage().isNull();
}

inline QIcon iconFromAbsolutePath(const QString &path, int px)
{
    if (!QFileInfo::exists(path))
        return {};
    if (path.endsWith(QLatin1String(".ico"), Qt::CaseInsensitive)) {
        const QImage image = loadIcoFile(path);
        if (image.isNull())
            return {};
        QIcon icon;
        icon.addPixmap(QPixmap::fromImage(image.scaled(px, px, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        icon.addPixmap(QPixmap::fromImage(image));
        return icon;
    }
    QIcon icon;
    icon.addFile(path, QSize(px, px));
    return iconLooksLoaded(icon) ? icon : QIcon();
}

inline QStringList themeIconSearchRoots()
{
    QStringList roots = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
    roots.append(QStringLiteral("/usr/share"));
    QStringList unique;
    for (const QString &root : roots) {
        const QString icons = QDir(root).filePath(QStringLiteral("icons"));
        if (!unique.contains(icons) && QFileInfo::exists(icons))
            unique.append(icons);
    }
    return unique;
}

inline QIcon iconFromThemeFile(const QString &name, int px)
{
    if (name.isEmpty() || QDir::isAbsolutePath(name))
        return {};
    const QStringList sizes{QStringLiteral("256x256"), QStringLiteral("128x128"), QStringLiteral("64x64"),
                            QStringLiteral("48x48"), QStringLiteral("32x32"), QStringLiteral("scalable")};
    const QStringList themes{QIcon::themeName(), QStringLiteral("hicolor"), QStringLiteral("ukui-icon-theme-default")};
    for (const QString &root : themeIconSearchRoots()) {
        for (const QString &theme : themes) {
            if (theme.isEmpty())
                continue;
            for (const QString &size : sizes) {
                const QDir dir(QDir(root).filePath(theme + QLatin1Char('/') + size + QStringLiteral("/apps")));
                const QStringList names{name + QStringLiteral(".png"), name + QStringLiteral(".svg")};
                for (const QString &file : names) {
                    const QString path = dir.filePath(file);
                    if (QFileInfo::exists(path)) {
                        const QIcon icon = iconFromAbsolutePath(path, px);
                        if (iconLooksLoaded(icon))
                            return icon;
                    }
                }
            }
        }
    }
    return {};
}

inline QIcon loadPinnedIcon(const PinnedApp &app, qreal devicePixelRatio = 1.)
{
    const int px = qMax(32, qRound(32 * devicePixelRatio));
    if (QDir::isAbsolutePath(app.iconName)) {
        const QIcon file = iconFromAbsolutePath(app.iconName, px);
        if (iconLooksLoaded(file))
            return file;
    }
    if (!app.iconName.isEmpty()) {
        QString name = app.iconName;
        name.replace(QStringLiteral("-symbolic"), QString());
        const QIcon file = iconFromThemeFile(name, px);
        if (iconLooksLoaded(file))
            return file;
        const QIcon theme = QIcon::fromTheme(name, QIcon::fromTheme(app.iconName));
        if (iconLooksLoaded(theme))
            return theme;
    }
    return QIcon::fromTheme(QStringLiteral("application-x-executable"));
}

inline bool pinnedMatchesWindow(const PinnedApp &app, const QString &wmClass, const QString &instanceName)
{
    const QString desktopId = QFileInfo(app.desktopPath).completeBaseName();
    const QStringList needles = {app.startupWmClass, app.id, desktopId, lastDnsComponent(app.id),
                                 lastDnsComponent(desktopId)};
    const QStringList haystack = {wmClass, instanceName, lastDnsComponent(wmClass), lastDnsComponent(instanceName)};
    for (const QString &needle : needles) {
        if (needle.trimmed().isEmpty() || isGenericClassToken(normalizeMatchToken(needle)))
            continue;
        for (const QString &hay : haystack) {
            if (hay.trimmed().isEmpty())
                continue;
            if (QString::compare(needle, hay, Qt::CaseInsensitive) == 0)
                return true;
            if (strongTokensMatch(needle, hay))
                return true;
        }
    }
    return false;
}
