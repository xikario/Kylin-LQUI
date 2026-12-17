#pragma once
#include <QColor>
#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVector>
class QWidget;
namespace AiSpaceUi
{
struct PathBoundary {
    QString clean;
    QString prefix;
    bool matches(const QString &normalizedChild) const
    {
        return !clean.isEmpty() && (normalizedChild == clean || normalizedChild.startsWith(prefix));
    }
};

QString cssColor(const QColor &color);
void styleModernCombos(QWidget *root);
QString normalizedPath(QString path);
QString fastNormalizedPath(const QString &path);
QString canonicalPath(const QString &path);
bool pathIsInside(const QString &path, const QString &folder);
QVector<PathBoundary> compilePathBoundaries(const QStringList &folders,
                                            const QStringList &roots = {});
bool pathMatchesBoundaries(const QString &path, const QVector<PathBoundary> &boundaries);
QString categoryTitle(const QString &category);
QString formattedFileSize(qint64 size);
QString formattedModified(const QDateTime &modified);
} // namespace AiSpaceUi
