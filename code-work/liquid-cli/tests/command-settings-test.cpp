#include "Settings.h"

#include <QDir>
#include <QTemporaryDir>
#include <QtTest>

class CommandSettingsTest : public QObject {
    Q_OBJECT
private slots:
    void commandPathsExpandHomeWithoutShellEvaluation() {
        QStringList args;
        QVERIFY(Settings::splitCommandArgs("  ~/.local/bin/codex --profile 'with spaces'",&args));
        QCOMPARE(args,(QStringList{QDir::homePath()+"/.local/bin/codex","--profile","with spaces"}));
        QVERIFY(Settings::splitCommandArgs(R"("$HOME/bin space/cmd" '$HOME/argument' ~/literal)",&args));
        QCOMPARE(args,(QStringList{QDir::homePath()+"/bin space/cmd","$HOME/argument","~/literal"}));
        QVERIFY(Settings::splitCommandArgs("$HOME/.local/bin/codex",&args));
        QCOMPARE(args.first(),QDir::homePath()+"/.local/bin/codex");
        for(const auto &bad:QStringList{"$HOME_OTHER/bin/codex","codex $HOME/argument","codex; false","codex | false","codex \""})
            QVERIFY2(!Settings::splitCommandArgs(bad,&args),qPrintable(bad));
    }
    void invalidCommandsArePreservedOnDisk() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        Settings s;
        s.file = dir.filePath("settings.json");
        s.command = "  codex | other-tool  ";
        s.normalize();
        QCOMPARE(s.command, QString("  codex | other-tool  "));
        QVERIFY(s.save());
        QCOMPARE(Settings::load(s.file).command, s.command);
    }
};

QTEST_GUILESS_MAIN(CommandSettingsTest)
#include "command-settings-test.moc"
