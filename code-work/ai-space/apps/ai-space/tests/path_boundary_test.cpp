#include "SpacePresentation.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <iostream>

static void require(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << message << std::endl;
        std::exit(1);
    }
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir temp;
    require(temp.isValid(), "temporary dir valid");

    const QString root = temp.path();
    const QString allowed = root + QStringLiteral("/allowed");
    const QString priv = allowed + QStringLiteral("/private");
    const QString sub = allowed + QStringLiteral("/sub");
    const QString alias = root + QStringLiteral("/alias");
    require(QDir().mkpath(priv), "mkpath private");
    require(QDir().mkpath(sub), "mkpath sub");
    require(QFile::link(allowed, alias), "symlink alias -> allowed");

    // 1. Live symlink-resolving pathIsInside checks.
    require(AiSpaceUi::pathIsInside(QStringLiteral("/data"), QStringLiteral("/")),
            "root contains /data");
    require(AiSpaceUi::pathIsInside(QStringLiteral("/data/a"), QStringLiteral("/data")),
            "/data contains /data/a");
    require(!AiSpaceUi::pathIsInside(QStringLiteral("/database"), QStringLiteral("/data")),
            "/data must not match /database");
    require(AiSpaceUi::pathIsInside(alias + QStringLiteral("/future/child"),
                                    priv + QStringLiteral("/../future")),
            "pathIsInside resolves symlinked and nonexistent descendants");

    // 2. Compiled boundaries: exact, child, prefix non-collision, root '/'.
    {
        const auto boundaries = AiSpaceUi::compilePathBoundaries({QStringLiteral("/data")});
        require(AiSpaceUi::pathMatchesBoundaries(QStringLiteral("/data"), boundaries),
                "exact boundary match");
        require(AiSpaceUi::pathMatchesBoundaries(QStringLiteral("/data/file.txt"), boundaries),
                "descendant boundary match");
        require(!AiSpaceUi::pathMatchesBoundaries(QStringLiteral("/database/file.txt"), boundaries),
                "sibling prefix must not collide");
        const auto rootBoundaries = AiSpaceUi::compilePathBoundaries({QStringLiteral("/")});
        require(AiSpaceUi::pathMatchesBoundaries(QStringLiteral("/anything/here"), rootBoundaries),
                "root '/' boundary matches absolute paths");
    }

    // 3. Symlinked excluded folder matches canonical path.
    {
        const auto boundaries =
            AiSpaceUi::compilePathBoundaries({alias + QStringLiteral("/private")});
        require(AiSpaceUi::pathMatchesBoundaries(priv + QStringLiteral("/secret.txt"), boundaries),
                "symlinked exclude matches canonical descendant");
        require(AiSpaceUi::pathMatchesBoundaries(alias + QStringLiteral("/private/secret.txt"),
                                                 boundaries),
                "symlinked exclude matches symlink descendant");
        require(
            !AiSpaceUi::pathMatchesBoundaries(allowed + QStringLiteral("/visible.txt"), boundaries),
            "visible sibling not excluded");
    }

    // 4. Symlinked root with canonical exclude matches symlinked entries.
    {
        const auto boundaries = AiSpaceUi::compilePathBoundaries({priv}, {alias});
        require(AiSpaceUi::pathMatchesBoundaries(alias + QStringLiteral("/private/secret.txt"),
                                                 boundaries),
                "canonical exclude matches symlinked root descendant");
        require(AiSpaceUi::pathMatchesBoundaries(priv + QStringLiteral("/secret.txt"), boundaries),
                "canonical exclude matches canonical descendant");
        require(
            !AiSpaceUi::pathMatchesBoundaries(alias + QStringLiteral("/visible.txt"), boundaries),
            "symlinked root visible file not excluded");
    }

    // 5. Ancestor of symlink target excluded covers symlinked sub-root.
    {
        const auto boundaries =
            AiSpaceUi::compilePathBoundaries({allowed}, {alias + QStringLiteral("/sub")});
        require(
            AiSpaceUi::pathMatchesBoundaries(alias + QStringLiteral("/sub/doc.txt"), boundaries),
            "ancestor exclude covers symlinked sub-root");
    }

    // 6. Scale/performance check: 120,000 normalized paths against 5 boundaries.
    {
        const QStringList fiveExcludes{
            QStringLiteral("/fixture/Docs/Codex"),
            QStringLiteral("/fixture/Docs/WPSDrive"),
            QStringLiteral("/fixture/Docs/phyfusion"),
            QStringLiteral("/fixture/Docs/WPS Cloud Files"),
            QStringLiteral("/fixture/Docs/isolated-test"),
        };
        const auto boundaries = AiSpaceUi::compilePathBoundaries(fiveExcludes);
        QVector<QString> paths;
        paths.reserve(120000);
        for (int i = 0; i < 120000; ++i) {
            paths.append(QStringLiteral("/fixture/Docs/Projects/item_%1/document.pdf").arg(i));
        }
        QElapsedTimer timer;
        timer.start();
        int hits = 0;
        for (const QString &p : paths) {
            if (AiSpaceUi::pathMatchesBoundaries(p, boundaries))
                ++hits;
        }
        const qint64 elapsedMs = timer.elapsed();
        require(hits == 0, "none of the project paths should match excludes");
        require(elapsedMs < 500, "120k boundary checks must complete well under 500 ms");
        std::cout << "120k path boundary checks completed in " << elapsedMs << " ms" << std::endl;
    }

    std::cout << "Path boundary tests passed" << std::endl;
    return 0;
}
