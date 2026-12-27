#include "Settings.h"
#include "FolderCli.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>

Settings Settings::load(const QString &path) {
    Settings s;
    s.file=path.isEmpty()?QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)+"/liquid-cli/settings.json":path;
    s.directory=QDir::homePath();
    s.command="codex";
    // Older installations may still have a standalone launcher in Peony.
    QFile peony(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)+"/peony-manager/cli-profiles.json");
    if(peony.open(QIODevice::ReadOnly)) {
        const auto p=QJsonDocument::fromJson(peony.readAll()).object();
        const auto command=p.value("command").toString(s.command);
        if (!command.startsWith(FolderCli::prefix)) s.command=command;
    }
    QFile f(s.file);
    if(f.open(QIODevice::ReadOnly)) {
        const auto o=QJsonDocument::fromJson(f.readAll()).object();
        s.width=o.value("width").toInt(s.width);s.height=o.value("height").toInt(s.height);
        s.animationMs=o.value("animationMs").toInt(s.animationMs);s.animation=o.value("animation").toString(s.animation);
        s.liquid=o.value("liquid").toInt(s.liquid);s.darken=o.value("darken").toInt(s.darken);
        s.hideDelay=o.value("hideDelay").toInt(s.hideDelay);s.fontSize=o.value("fontSize").toInt(s.fontSize);
        s.directory=o.value("directory").toString(s.directory);s.command=o.value("command").toString(s.command);
        s.permissions=o.value("permissions").toString(s.permissions);s.contextLimitK=o.value("contextLimitK").toInt(s.contextLimitK);
        s.idleStopMinutes=o.value("idleStopMinutes").toInt(s.idleStopMinutes);
        s.followLauncherMaterial=o.value("followLauncherMaterial").toBool(true);
        s.residentOnLogin=o.value("residentOnLogin").toBool(s.residentOnLogin);
        s.translationLanguage=o.value("translationLanguage").toString(s.translationLanguage);
        s.model=o.value("model").toString();s.reasoningEffort=o.value("reasoningEffort").toString();
        s.defaultReplyMode=o.value("defaultReplyMode").toString("normal");
        s.quickModel=o.value("quickModel").toString(s.quickModel);
        s.quickReasoningEffort=o.value("quickReasoningEffort").toString(s.quickReasoningEffort);
        s.quickFast=o.value("quickFast").toBool(false);
        s.normalFast=o.value("normalFast").toBool(false);
        s.backend=o.value("backend").toString("codex");s.sessionMode=o.value("sessionMode").toString();
        s.backendProfiles=o.value("backendProfiles").toObject();
    }
    // Restore the saved Codex profile when opening a retired Qwen selection.
    if (s.backend == "qwen") s.selectBackend("codex");
    else s.normalize();
    return s;
}
void Settings::normalize() {
    // The old HTTP route had different model IDs, permissions and session files.
    // Restore the user's CLI profile (or its defaults) before launching anything.
    if(backend=="commandcode"){
        directory=QDir::homePath();
        selectBackend("commandcode-cli");
        return;
    }
    backendProfiles.remove("commandcode");
    if(defaultReplyMode!="quick")defaultReplyMode="normal";
    if(backend!="claude"&&backend!="qwen"&&backend!="deepseek"&&backend!="commandcode-cli"&&backend!="workbuddy")backend="codex";
    cliName=backendName(backend);
    width=qBound(360,width,1000);height=qBound(420,height,1400);animationMs=qBound(80,animationMs,500);
    liquid=qBound(0,liquid,100);darken=qBound(0,darken,65);hideDelay=qBound(200,hideDelay,3000);fontSize=qBound(8,fontSize,20);
    contextLimitK=qBound(32,contextLimitK,765);idleStopMinutes=qBound(0,idleStopMinutes,240);
    // 0.1.0 terminal drawer values migrate to the closest new motion.
    if(animation=="spring"||animation=="smooth")animation="float";
    if(animation!="none"&&animation!="float"&&animation!="slide")animation="float";
    if(permissions!="config"&&permissions!="ask"&&permissions!="workspace"&&permissions!="full")permissions="config";
    if(!QDir(directory).exists())directory=QDir::homePath();
    translationLanguage=translationLanguage.trimmed().left(80);if(translationLanguage.isEmpty())translationLanguage="简体中文";
    model=model.trimmed();reasoningEffort=reasoningEffort.trimmed();sessionMode=sessionMode.trimmed();
    quickModel=quickModel.trimmed();if(quickModel.isEmpty())quickModel="gpt-6-luna";
    quickReasoningEffort=quickReasoningEffort.trimmed();
}
QString Settings::backendName(const QString &id) {return id=="claude"?QString("Claude Code"):id=="qwen"?QString("千问 Qwen Code"):id=="deepseek"?QString("DeepSeek Harness"):id=="commandcode-cli"?QString("Command Code"):id=="workbuddy"?QString("WorkBuddy Code"):QString("Codex");}
QString Settings::defaultCommand(const QString &id) {return id=="claude"?QString("claude-agent-acp"):id=="qwen"?QString("qwen"):id=="deepseek"?QString("dsh"):id=="commandcode-cli"?QString("cmd"):id=="workbuddy"?QString("codebuddy"):QString("codex");}
QString Settings::invalidCommandMessage() {
    return QStringLiteral("CLI 启动命令为空、引号不匹配或包含不支持的字符；请填写可执行文件和参数，不要使用 Shell 管道、重定向或变量（可执行文件路径开头的 ~/ 和 $HOME 除外）。");
}
bool Settings::splitCommandArgs(const QString &command, QStringList *out) {
    if (out) out->clear();
    if (command.trimmed().isEmpty() || command.contains(QChar(0))) return false;
    QStringList args;
    QString current;
    bool inSingle = false, inDouble = false, hasToken = false;
    for (int i = 0; i < command.size(); ++i) {
        const QChar ch = command.at(i);
        if (inSingle) {
            if (ch == QLatin1Char('\'')) inSingle = false;
            else current.append(ch);
            continue;
        }
        // Only this literal prefix is expanded; no shell or general variable
        // interpolation is used, and arguments retain their original values.
        if (ch == QLatin1Char('$') && args.isEmpty() && current.isEmpty()
            && command.midRef(i, 5) == QLatin1String("$HOME")) {
            const QChar next = i + 5 < command.size() ? command.at(i + 5) : QChar();
            if (next.isNull() || next == QLatin1Char('/')
                || (inDouble ? next == QLatin1Char('"') : next.isSpace())) {
                current.append(QLatin1String("$HOME"));
                i += 4;
                hasToken = true;
                continue;
            }
        }
        if (inDouble) {
            if (ch == QLatin1Char('"')) {
                inDouble = false;
            } else if (ch == QLatin1Char('\\') && i + 1 < command.size()) {
                current.append(command.at(++i));
            } else if (ch == QLatin1Char('$') || ch == QLatin1Char('`')
                       || ch == QLatin1Char('\n') || ch == QLatin1Char('\r')) {
                return false;
            } else {
                current.append(ch);
            }
            continue;
        }
        if (ch == QLatin1Char('\'')) {
            inSingle = true; hasToken = true;
        } else if (ch == QLatin1Char('"')) {
            inDouble = true; hasToken = true;
        } else if (ch == QLatin1Char('\\')) {
            if (i + 1 >= command.size()) return false;
            current.append(command.at(++i));
            hasToken = true;
        } else if (ch.isSpace()) {
            if (ch == QLatin1Char('\n') || ch == QLatin1Char('\r')) return false;
            if (hasToken) {
                args.append(current);
                current.clear();
                hasToken = false;
            }
        } else if (ch == QLatin1Char(';') || ch == QLatin1Char('|') || ch == QLatin1Char('&')
                   || ch == QLatin1Char('`') || ch == QLatin1Char('$')
                   || ch == QLatin1Char('>') || ch == QLatin1Char('<')) {
            return false;
        } else {
            current.append(ch);
            hasToken = true;
        }
    }
    if (inSingle || inDouble) return false;
    if (hasToken) args.append(current);
    if (args.isEmpty() || args.first().isEmpty()) return false;
    auto &program = args.first();
    if (program.startsWith(QLatin1String("~/")))
        program.replace(0, 1, QDir::homePath());
    else if (program == QLatin1String("$HOME") || program.startsWith(QLatin1String("$HOME/")))
        program.replace(0, 5, QDir::homePath());
    if (out) *out = args;
    return true;
}
void Settings::selectBackend(const QString &requested) {
    const auto id=requested=="commandcode"?QStringLiteral("commandcode-cli"):requested;
    if(id==backend)return;
    backendProfiles[backend]=QJsonObject{{"command",command},{"directory",directory},{"model",model},{"reasoningEffort",reasoningEffort},{"sessionMode",sessionMode},{"permissions",permissions}};
    backend=id;const auto p=backendProfiles.value(id).toObject();
    command=p.value("command").toString(defaultCommand(id));directory=p.value("directory").toString(directory);model=p.value("model").toString();
    reasoningEffort=p.value("reasoningEffort").toString();sessionMode=p.value("sessionMode").toString();permissions=p.value("permissions").toString("config");normalize();
}
QJsonObject Settings::json() const {
    auto profiles=backendProfiles;profiles[backend]=QJsonObject{{"command",command},{"directory",directory},{"model",model},{"reasoningEffort",reasoningEffort},{"sessionMode",sessionMode},{"permissions",permissions}};
    return {{"version",3},{"followLauncherMaterial",followLauncherMaterial},{"translationLanguage",translationLanguage},{"residentOnLogin",residentOnLogin},{"backend",backend},{"backendProfiles",profiles},{"sessionMode",sessionMode},{"width",width},{"height",height},{"animation",animation},{"animationMs",animationMs},
        {"liquid",liquid},{"darken",darken},{"hideDelay",hideDelay},{"fontSize",fontSize},{"directory",directory},
        {"command",command},{"permissions",permissions},{"contextLimitK",contextLimitK},{"idleStopMinutes",idleStopMinutes},
        {"model",model},{"reasoningEffort",reasoningEffort},{"defaultReplyMode",defaultReplyMode},
        {"quickModel",quickModel},{"quickReasoningEffort",quickReasoningEffort},{"quickFast",quickFast},{"normalFast",normalFast}};
}
bool Settings::save(QString *error) const {
    QDir().mkpath(QFileInfo(file).absolutePath());QSaveFile f(file);
    if(!f.open(QIODevice::WriteOnly)){if(error)*error=f.errorString();return false;}
    f.setPermissions(QFile::ReadOwner|QFile::WriteOwner);
    if(f.write(QJsonDocument(json()).toJson())<0||!f.commit()){if(error)*error=f.errorString();return false;}
    return true;
}
