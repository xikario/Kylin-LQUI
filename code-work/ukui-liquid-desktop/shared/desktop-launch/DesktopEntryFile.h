#pragma once
#include <QDir>
#include <QFile>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QSaveFile>
#include <QHash>
#include <QVariant>

// Desktop entries are not Qt INI files: commas and semicolons are literal,
// localized keys are preserved and group names must never be percent-encoded.
namespace DesktopEntryFile {
inline QStringList applicationDirs(bool includeDesktopShortcuts)
{
    QStringList dirs;
    const auto addDir = [&dirs](const QString &path) {
        if (path.isEmpty()) return;
        const QString clean = QDir::cleanPath(path);
        if (!dirs.contains(clean))
            dirs.append(clean);
    };

    const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    QString dataHome = env.value("XDG_DATA_HOME");
    if (dataHome.isEmpty())
        dataHome = QDir::homePath() + "/.local/share";
    addDir(dataHome + "/applications");

    for (const QString &path : QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation))
        addDir(path + "/applications");

    const QString dataDirs = env.value("XDG_DATA_DIRS",
                                       QStringLiteral("/usr/local/share:/usr/share"));
    for (const QString &base : dataDirs.split(':', QString::SkipEmptyParts))
        addDir(base + "/applications");

    addDir("/var/lib/flatpak/exports/share/applications");
    addDir(dataHome + "/flatpak/exports/share/applications");
    addDir("/var/lib/snapd/desktop/applications");
    if (includeDesktopShortcuts) {
        addDir(QDir::homePath() + "/Desktop");
        addDir(QDir::homePath() + "/桌面");
    }

    // A few locally unpacked apps place desktop files under ~/应用/*/usr/share/applications.
    const QStringList localRoots = {
        QDir::homePath() + "/应用",
        QDir::homePath() + "/Applications",
        QDir::homePath() + "/apps",
    };
    for (const QString &rootPath : localRoots) {
        QDir root(rootPath);
        if (!root.exists()) continue;
        const QFileInfoList children = root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QFileInfo &child : children)
            addDir(child.absoluteFilePath() + "/usr/share/applications");
    }

    return dirs;
}

inline QString decode(const QString &raw) {
    QString value;
    for(int i=0;i<raw.size();++i) {
        if(raw[i]=='\\' && i+1<raw.size()) {
            const QChar next=raw[++i];
            if(next=='s')value+=' ';else if(next=='n')value+='\n';
            else if(next=='t')value+='\t';else if(next=='r')value+='\r';
            else if(next=='\\')value+='\\';else {value+='\\';value+=next;}
        } else value+=raw[i];
    }
    return value;
}
class Reader {
public:
    explicit Reader(const QString &path) {
        QFile file(path);if(!file.open(QIODevice::ReadOnly))return;
        bool entry=false;
        for(const QString &line:QString::fromUtf8(file.readAll()).split('\n')) {
            const QString trimmed=line.trimmed();
            if(trimmed.startsWith('[')){entry=trimmed=="[Desktop Entry]";continue;}
            if(!entry||trimmed.startsWith('#'))continue;
            const int equals=line.indexOf('=');if(equals<=0)continue;
            values.insert(line.left(equals).trimmed(),decode(line.mid(equals+1).trimmed()));
        }
    }
    QVariant value(const QString &key,const QVariant &fallback={}) const {
        return values.contains(key)?QVariant(values.value(key)):fallback;
    }
private:QHash<QString,QString> values;
};
inline bool setIcon(const QString &path,QString icon) {
    QFile input(path);if(!input.open(QIODevice::ReadOnly))return false;
    const QFileDevice::Permissions originalPerms=input.permissions();
    QByteArray bytes=input.readAll();input.close();
    QList<QByteArray> lines=bytes.split('\n');bool entry=false,found=false,group=false;
    icon.replace("\\","\\\\");icon.replace("\n","\\n");icon.replace("\r","\\r");icon.replace("\t","\\t");
    const QByteArray replacement="Icon="+icon.toUtf8();
    for(int i=0;i<lines.size();++i) {
        const QByteArray trimmed=lines[i].trimmed();
        if(trimmed.startsWith('[')) {
            if(entry&&!found){lines.insert(i++,replacement);found=true;}
            entry=trimmed=="[Desktop Entry]";group|=entry;
        } else if(entry) {
            const int eq=trimmed.indexOf('=');
            if(eq>0&&trimmed.left(eq).trimmed()=="Icon") {
                if(!found){lines[i]=replacement;found=true;}else lines.removeAt(i--);
            }
        }
    }
    if(!group)return false;
    if(!found)lines.append(replacement);
    bytes=lines.join('\n');QSaveFile output(path);
    if(!output.open(QIODevice::WriteOnly))return false;
    output.setPermissions(originalPerms);
    return output.write(bytes)==bytes.size()&&output.commit();
}
}
