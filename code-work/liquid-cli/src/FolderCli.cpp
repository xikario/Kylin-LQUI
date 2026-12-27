#include "FolderCli.h"
#include "AcpClient.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QTextStream>
#include <sys/file.h>
#include <unistd.h>

namespace {
QString quote(QString value) {
    return "'" + value.replace("'", "'\\''") + "'";
}

QString tomlEscape(QString value) {
    return value.replace('\\', "\\\\").replace('"', "\\\"");
}

QString launchCommand(const Settings &s, QStringList cmdTokens) {
    QString program;
    QStringList args;
    if (s.backend == "deepseek" || s.backend == "claude") {
        // Reuse the ACP launch command, including any provider-specific wrapper.
        program = QStringLiteral("\"$HOME/.local/bin/liquid-cli\"");
        program += s.backend == "claude" ? " --folder-claude" : " --folder-harness";
        args << s.command << s.model << s.reasoningEffort << s.sessionMode;
    } else {
        program = quote(cmdTokens.takeFirst());
        args << cmdTokens;
        if (!s.model.isEmpty()) args << "--model" << s.model;
        if (s.backend == "codex") {
            if (!s.reasoningEffort.isEmpty())
                args << "-c" << ("model_reasoning_effort=\"" + tomlEscape(s.reasoningEffort) + "\"");
            if (!s.serviceTierForTurn.isEmpty())
                args << "-c" << ("service_tier=\"" + tomlEscape(s.serviceTierForTurn) + "\"");
        } else if (s.backend == "commandcode-cli" && !s.reasoningEffort.isEmpty()) {
            args << "--effort" << s.reasoningEffort;
        }
    }
    for (const QString &arg : args) program += " " + quote(arg);
    return FolderCli::prefix + program;
}
}

FolderCli::Link FolderCli::sync(const Settings &s) {
    const QString path = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
                       + "/peony-manager/cli-profiles.json";
    QFile profile(path);
    if (!profile.exists()) return Link::Absent;
    // Peony Manager uses flock on this same persistent file around read/modify/write.
    QFile lock(path + ".lock");
    if (!lock.open(QIODevice::ReadWrite)) return Link::Error;
    if (flock(lock.handle(), LOCK_EX | LOCK_NB) != 0)
        return errno == EWOULDBLOCK ? Link::Locked : Link::Error;
    if (!profile.open(QIODevice::ReadOnly)) return Link::Error;
    const auto document = QJsonDocument::fromJson(profile.readAll());
    if (!document.isObject()) return Link::Error;
    auto next = document.object();
    if (!next.value("enabled").toBool(true)) return Link::Absent;
    const QString previous = next.value("command").toString();
    if (!previous.startsWith(prefix) &&
        (previous.isEmpty() || previous != next.value("managedCommand").toString()))
        return Link::Custom;
    QStringList cmdTokens;
    if (!Settings::splitCommandArgs(s.command, &cmdTokens)) return Link::InvalidCommand;
    const QString command = launchCommand(s, cmdTokens);
    if (command.size() > 4096 || command.contains(QChar::Null)) return Link::Error;
    next["command"] = command;
    next["name"] = s.cliName + " CLI";
    next["menuLabel"] = "在此打开 " + next.value("name").toString();
    next["modelArgsApplicable"] = false;
    if (next == document.object()) return Link::Linked;
    QSaveFile output(path);
    if (!output.open(QIODevice::WriteOnly)) return Link::Error;
    const auto bytes = QJsonDocument(next).toJson();
    if (output.write(bytes) != bytes.size() || !output.commit()) return Link::Error;
    return Link::Linked;
}

int FolderCli::runAcp(int argc, char **argv) {
    if (argc != 6) return 2;
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    Settings s;
    s.selectBackend(args.at(1) == "--folder-claude" ? "claude" : "deepseek");
    s.directory = QDir::currentPath();
    s.command = args.at(2);
    s.model = args.at(3);
    s.reasoningEffort = args.at(4);
    s.sessionMode = args.at(5);
    AcpClient client;
    client.configure(s);
    QTextStream out(stdout);
    out.setCodec("UTF-8");
    QFile input;
    if (!input.open(stdin, QIODevice::ReadOnly | QIODevice::Unbuffered)) return 1;
    QSocketNotifier keyboard(STDIN_FILENO, QSocketNotifier::Read);
    QList<QJsonValue> approvals;
    QString answer;
    auto prompt = [&] {
        if (!approvals.isEmpty()) {
            const auto options = client.approvalOptions(approvals.first());
            for (int i = 0; i < options.size(); ++i)
                out << i + 1 << ". " << options.at(i).first << '\n';
            out << QStringLiteral("请选择编号 > ");
        } else if (!client.busy()) out << "> ";
        out.flush();
    };
    QObject::connect(&client, &AgentClient::approvalRequested, &app,
                     [&](const QJsonValue &id, const QString &title, const QString &detail) {
        approvals.append(id);
        out << '\n' << title << '\n' << detail << '\n';
        prompt();
    });
    QObject::connect(&client, &AgentClient::approvalClosed, &app, [&](const QJsonValue &id) {
        approvals.removeAll(id);
        if (!approvals.isEmpty()) prompt();
    });
    QObject::connect(&client, &AgentClient::answer, &app, [&](const QString &text) {
        out << (text.startsWith(answer) ? text.mid(answer.size()) : "\n" + text);
        out.flush();
        answer = text;
    });
    QObject::connect(&client, &AgentClient::turnFinished, &app,
                     [&](const QString &, const QString &error, const QString &summary) {
        out << '\n';
        if (!error.isEmpty()) out << error << '\n';
        if (!summary.isEmpty()) out << summary << '\n';
        prompt();
    });
    QObject::connect(&keyboard, &QSocketNotifier::activated, &app, [&] {
        const auto line = input.readLine();
        const QString text = QString::fromUtf8(line).trimmed();
        if (line.isEmpty() || text == "/exit") { app.quit(); return; }
        if (text == "/stop") { client.interrupt(); return; }
        if (!approvals.isEmpty()) {
            const auto options = client.approvalOptions(approvals.first());
            bool ok = false;
            const int number = text.toInt(&ok);
            if (ok && number > 0 && number <= options.size())
                client.answerApproval(QJsonValue(approvals.first()), options.at(number - 1).second);
            else prompt();
        } else if (client.busy()) {
            out << QStringLiteral("正在回复，输入 /stop 可停止。\n");
            out.flush();
        } else if (!text.isEmpty()) {
            answer.clear();
            client.send(text, {});
        } else prompt();
    });
    out << s.cliName << QStringLiteral(" · ") << (s.model.isEmpty() ? QStringLiteral("跟随工具默认模型") : s.model)
        << QStringLiteral("\n输入 /stop 停止回复，/exit 退出。\n");
    prompt();
    const int result = app.exec();
    client.stop();
    return result;
}
