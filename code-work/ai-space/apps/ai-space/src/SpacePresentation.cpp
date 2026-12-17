#include "SpacePresentation.h"
#include <QDir>
#include <QFileInfo>
#include <QSet>
namespace AiSpaceUi
{
QString normalizedPath(QString path)
{
    path = QDir::cleanPath(path);
    while (path.size() > 1 && path.endsWith(QLatin1Char('/')))
        path.chop(1);
    return path;
}

QString fastNormalizedPath(const QString &path)
{
    if (!path.isEmpty() && path.at(0) == QLatin1Char('/') &&
        (path.size() == 1 || path.at(path.size() - 1) != QLatin1Char('/')) &&
        !path.contains(QLatin1String("//")) && !path.contains(QLatin1String("/./")) &&
        !path.contains(QLatin1String("/../")) && !path.endsWith(QLatin1String("/.")) &&
        !path.endsWith(QLatin1String("/.."))) {
        return path;
    }
    return normalizedPath(path);
}

QString canonicalPath(const QString &path)
{
    if (path.isEmpty())
        return {};
    QString value = QFileInfo(path).absoluteFilePath();
    QStringList suffix;
    while (!QFileInfo(value).exists() && !QFileInfo(value).isSymLink()) {
        const QFileInfo current(value);
        suffix.prepend(current.fileName());
        const QString up = current.absolutePath();
        if (up == value)
            break;
        value = up;
    }
    const QString resolved = QFileInfo(value).canonicalFilePath();
    if (!resolved.isEmpty())
        value = resolved;
    for (const auto &part : suffix)
        value = QDir(value).filePath(part);
    return normalizedPath(value);
}

bool pathIsInside(const QString &path, const QString &folder)
{
    if (path.isEmpty() || folder.isEmpty())
        return false;
    const QString child = canonicalPath(path);
    const QString parent = canonicalPath(folder);
    return !parent.isEmpty() &&
           (child == parent ||
            child.startsWith(parent == QLatin1String("/") ? parent : parent + QLatin1Char('/')));
}

QVector<PathBoundary> compilePathBoundaries(const QStringList &folders, const QStringList &roots)
{
    struct RootAlias {
        QString canon;
        QString canonPrefix;
        QString norm;
    };
    QVector<RootAlias> aliases;
    for (const QString &root : roots) {
        if (root.isEmpty())
            continue;
        const QString normRoot = normalizedPath(root);
        const QString canonRoot = canonicalPath(root);
        if (!normRoot.isEmpty() && !canonRoot.isEmpty() && canonRoot != normRoot) {
            const QString canonPrefix =
                canonRoot == QLatin1String("/") ? canonRoot : canonRoot + QLatin1Char('/');
            aliases.append({canonRoot, canonPrefix, normRoot});
        }
    }

    QSet<QString> seen;
    QVector<PathBoundary> result;
    auto addBoundary = [&seen, &result](const QString &clean) {
        if (clean.isEmpty() || seen.contains(clean))
            return;
        seen.insert(clean);
        result.append({clean, clean == QLatin1String("/") ? clean : clean + QLatin1Char('/')});
    };

    for (const QString &folder : folders) {
        if (folder.isEmpty())
            continue;
        const QString normFolder = normalizedPath(folder);
        const QString canonFolder = canonicalPath(folder);
        addBoundary(normFolder);
        addBoundary(canonFolder);
        if (canonFolder.isEmpty())
            continue;
        const QString canonFolderPrefix =
            canonFolder == QLatin1String("/") ? canonFolder : canonFolder + QLatin1Char('/');
        for (const RootAlias &alias : aliases) {
            if (canonFolder == alias.canon || canonFolder.startsWith(alias.canonPrefix)) {
                const QString relative =
                    alias.canon == QLatin1String("/")
                        ? canonFolder.mid(1)
                        : canonFolder.mid(alias.canon.size() +
                                          (canonFolder.size() > alias.canon.size() ? 1 : 0));
                const QString mapped = relative.isEmpty()
                                           ? alias.norm
                                           : (alias.norm == QLatin1String("/")
                                                  ? QLatin1Char('/') + relative
                                                  : alias.norm + QLatin1Char('/') + relative);
                addBoundary(normalizedPath(mapped));
            } else if (alias.canon == canonFolder || alias.canon.startsWith(canonFolderPrefix)) {
                addBoundary(alias.norm);
            }
        }
    }
    return result;
}

bool pathMatchesBoundaries(const QString &path, const QVector<PathBoundary> &boundaries)
{
    if (boundaries.isEmpty() || path.isEmpty())
        return false;
    const QString clean = fastNormalizedPath(path);
    for (const PathBoundary &boundary : boundaries) {
        if (boundary.matches(clean))
            return true;
    }
    return false;
}

QString categoryTitle(const QString &category)
{
    if (category == QLatin1String("image"))
        return QStringLiteral("图片");
    if (category == QLatin1String("pdf"))
        return QStringLiteral("PDF");
    if (category == QLatin1String("presentation"))
        return QStringLiteral("演示");
    if (category == QLatin1String("spreadsheet"))
        return QStringLiteral("表格");
    if (category == QLatin1String("document"))
        return QStringLiteral("文档");
    return QStringLiteral("其他");
}

QString formattedFileSize(qint64 size)
{
    if (size < 0)
        return QString();
    constexpr qreal kib = 1024.0;
    constexpr qreal mib = kib * 1024.0;
    constexpr qreal gib = mib * 1024.0;
    if (size >= gib)
        return QStringLiteral("%1 GB").arg(size / gib, 0, 'f', 1);
    if (size >= mib)
        return QStringLiteral("%1 MB").arg(size / mib, 0, 'f', 1);
    if (size >= kib)
        return QStringLiteral("%1 KB").arg(size / kib, 0, 'f', 0);
    return QStringLiteral("%1 B").arg(size);
}

QString formattedModified(const QDateTime &modified)
{
    if (!modified.isValid())
        return QString();
    const QDateTime local = modified.toLocalTime();
    const QDate today = QDate::currentDate();
    if (local.date() == today)
        return QStringLiteral("今天 %1").arg(local.time().toString(QStringLiteral("HH:mm")));
    if (local.date() == today.addDays(-1))
        return QStringLiteral("昨天 %1").arg(local.time().toString(QStringLiteral("HH:mm")));
    return local.toString(QStringLiteral("MM-dd HH:mm"));
}

} // namespace AiSpaceUi

#include <QComboBox>
#include <QListView>
namespace AiSpaceUi
{
QString cssColor(const QColor &color)
{
    return QStringLiteral("rgba(%1,%2,%3,%4)")
        .arg(color.red())
        .arg(color.green())
        .arg(color.blue())
        .arg(color.alpha());
}

void styleModernCombos(QWidget *root)
{
    if (!root)
        return;
    const QList<QComboBox *> combos = root->findChildren<QComboBox *>();
    for (QComboBox *combo : combos) {
        if (!qobject_cast<QListView *>(combo->view())) {
            auto *view = new QListView(combo);
            view->setFrameShape(QFrame::NoFrame);
            combo->setView(view);
        }
    }
}

} // namespace AiSpaceUi
