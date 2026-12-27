#include "LiquidOpticsRenderer.h"
#include "LiquidMaterial.h"
#include "ShapeField.h"
#include <QApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPainterPath>
#include <QTemporaryDir>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <QEventLoop>
#include <QTimer>

static void fail(const char *message)
{
    qCritical() << message;
    std::exit(1);
}

static QImage asymmetricProbe(const QSize &size, qreal dpr)
{
    QImage image(size, QImage::Format_RGB32);
    image.setDevicePixelRatio(dpr);
    const int w = size.width(), h = size.height();
    for (int y = 0; y < h; ++y) {
        auto *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const int vertical = y < h / 2 ? 0 : 1;
            const int horizontal = x < w / 2 ? 0 : 1;
            int r = vertical ? 36 : 220;
            int g = 28;
            int b = vertical ? 210 : 32;
            if (horizontal == 0) { g = 170; r = qMin(255, r / 2 + 20); }
            else { r = qMin(255, r + 40); g = qMin(255, g + 150); b = qMax(0, b - 40); }
            if (std::abs(x - w / 2) < qMax(4, w / 48)) {
                r = 255; g = 255; b = 230;
            }
            line[x] = qRgb(r, g, b);
        }
    }
    return image;
}

static QColor sample(const QImage &image, qreal nx, qreal ny)
{
    const int x = qBound(0, qRound((image.width() - 1) * nx), image.width() - 1);
    const int y = qBound(0, qRound((image.height() - 1) * ny), image.height() - 1);
    return image.pixelColor(x, y);
}

static qreal luma(const QColor &c)
{
    return 0.299 * c.redF() + 0.587 * c.greenF() + 0.114 * c.blueF();
}

static QJsonObject signature(const QImage &image)
{
    const QColor top = sample(image, 0.38, 0.18);
    const QColor bottom = sample(image, 0.38, 0.82);
    const QColor left = sample(image, 0.18, 0.50);
    const QColor right = sample(image, 0.82, 0.50);
    const QColor topLeft = sample(image, 0.16, 0.16);
    const QColor bottomRight = sample(image, 0.84, 0.84);
    const QColor stripe = sample(image, 0.50, 0.50);
    QJsonObject object;
    auto pack = [](const QColor &c) {
        return QJsonObject{{"r", c.red()}, {"g", c.green()}, {"b", c.blue()}};
    };
    object.insert(QStringLiteral("top"), pack(top));
    object.insert(QStringLiteral("bottom"), pack(bottom));
    object.insert(QStringLiteral("left"), pack(left));
    object.insert(QStringLiteral("right"), pack(right));
    object.insert(QStringLiteral("topLeft"), pack(topLeft));
    object.insert(QStringLiteral("bottomRight"), pack(bottomRight));
    object.insert(QStringLiteral("stripe"), pack(stripe));
    object.insert(QStringLiteral("topRedderThanBottom"), top.red() > bottom.red() + 20);
    object.insert(QStringLiteral("bottomBluerThanTop"), bottom.blue() > top.blue() + 20);
    object.insert(QStringLiteral("leftGreenerThanRight"), left.green() > right.green());
    object.insert(QStringLiteral("rightYellowerThanLeft"), right.red() + right.green() > left.red() + left.green());
    object.insert(QStringLiteral("highlightTopLeft"), luma(topLeft) >= luma(bottomRight) - 0.02);
    return object;
}

static QPainterPath jaggedOutline(const QRectF &box)
{
    QPainterPath path;
    const int teeth = 32;
    const qreal w = box.width(), h = box.height();
    path.moveTo(box.topLeft());
    for (int i = 0; i <= teeth; ++i) {
        const qreal t = i / qreal(teeth);
        const qreal x = box.left() + t * w;
        const qreal y = box.top() + ((i % 2) ? 10.0 : 0.0);
        path.lineTo(x, y);
    }
    for (int i = 1; i <= teeth; ++i) {
        const qreal t = i / qreal(teeth);
        const qreal y = box.top() + t * h;
        const qreal x = box.right() - ((i % 2) ? 12.0 : 0.0);
        path.lineTo(x, y);
    }
    for (int i = 1; i <= teeth; ++i) {
        const qreal t = i / qreal(teeth);
        const qreal x = box.right() - t * w;
        const qreal y = box.bottom() - ((i % 2) ? 9.0 : 0.0);
        path.lineTo(x, y);
    }
    for (int i = 1; i < teeth; ++i) {
        const qreal t = i / qreal(teeth);
        const qreal y = box.bottom() - t * h;
        const qreal x = box.left() + ((i % 2) ? 11.0 : 0.0);
        path.lineTo(x, y);
    }
    path.closeSubpath();
    return path;
}

static QImage bruteShapeField(const QPainterPath &path, QSize pixels, qreal dpr, qreal maxDist)
{
    if (path.isEmpty()) return {};
    QImage mask(pixels, QImage::Format_ARGB32_Premultiplied);
    mask.fill(Qt::transparent);
    { QPainter p(&mask); p.setRenderHint(QPainter::Antialiasing); p.scale(dpr, dpr); p.fillPath(path, Qt::white); }
    const QPolygonF polygon = path.toFillPolygon();
    struct Segment { qreal x, y, dx, dy, inverseLength; };
    QVector<Segment> segments;
    segments.reserve(polygon.size());
    for (int i = 0; i + 1 < polygon.size(); ++i) {
        const QPointF delta = polygon[i + 1] - polygon[i];
        const qreal length = QPointF::dotProduct(delta, delta);
        segments.append({polygon[i].x(), polygon[i].y(), delta.x(), delta.y(), length > 0 ? 1.0 / length : 0});
    }
    QImage field(pixels, QImage::Format_RGB32);
    const qreal maxDistSq = maxDist * maxDist;
    for (int y = 0; y < pixels.height(); ++y) {
        auto *out = reinterpret_cast<QRgb *>(field.scanLine(y));
        const auto *coverage = reinterpret_cast<const QRgb *>(mask.constScanLine(y));
        for (int x = 0; x < pixels.width(); ++x) {
            const qreal px = (x + 0.5) / dpr, py = (y + 0.5) / dpr;
            qreal distanceSquared = maxDistSq;
            for (const auto &edge : segments) {
                const qreal ox = px - edge.x, oy = py - edge.y;
                const qreal t = qBound(0.0, (ox * edge.dx + oy * edge.dy) * edge.inverseLength, 1.0);
                const qreal nx = ox - t * edge.dx, ny = oy - t * edge.dy;
                distanceSquared = qMin(distanceSquared, nx * nx + ny * ny);
            }
            const int alpha = qAlpha(coverage[x]);
            const qreal distance = std::sqrt(distanceSquared) * (alpha >= 128 ? -1 : 1);
            const int encoded = qBound(0, qRound(32768 + distance * 64), 65535);
            out[x] = qRgb(encoded / 256, encoded % 256, alpha);
        }
    }
    return field;
}

int main(int argc, char **argv)
{
    QTemporaryDir config;
    qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
    QApplication app(argc, argv);

    const bool gpuPass = !app.arguments().contains("--cpu");
    if (!gpuPass) qputenv("UKUI_LIQUID_GLASS_NO_GL", "1");

    const int dprArg = app.arguments().indexOf("--dpr");
    const qreal dpr = dprArg < 0 ? 1.0 : app.arguments().value(dprArg + 1).toDouble();
    if (dpr <= 0) fail("invalid DPR");
    const QSize wallpaperPixels = QSize(1920, 1080) * dpr;
    const QImage wallpaper = asymmetricProbe(wallpaperPixels, dpr);
    const QRect card(480, 270, 960, 540);
    const QPainterPath shape = jaggedOutline(QRectF(0, 0, card.width(), card.height()));
    if (shape.toFillPolygon().size() < 60) fail("complex outline must have 60+ vertices");

    LiquidOpticsRenderer renderer;
    renderer.setCornerExponent(3.0);
    QElapsedTimer timer;
    timer.start();
    renderer.setWallpaper(wallpaper);
    QImage first = renderer.renderPanel(card, 22, shape);
    const qint64 firstMs = timer.elapsed();
    if (first.size() != card.size() * dpr || first.devicePixelRatio() != dpr)
        fail("first render has incorrect size or DPR");
    if (gpuPass && !renderer.usedGpu()) {
        qWarning() << "GPU unavailable, skip V6 GPU bench";
        return 77;
    }
    if (!gpuPass && renderer.usedGpu()) fail("CPU pass used GPU");

    qint64 repeatSum = 0;
    QImage repeat;
    for (int i = 0; i < 10; ++i) {
        timer.restart();
        repeat = renderer.renderPanel(card, 22, shape);
        repeatSum += timer.elapsed();
    }
    const qreal repeatMean = repeatSum / 10.0;
    if (repeat != first) fail("repeat render must be deterministic");

    const QJsonObject colors = signature(first);
    qInfo() << "signature" << QJsonDocument(colors).toJson(QJsonDocument::Compact)
            << "gpu" << renderer.usedGpu() << "alphaTop" << sample(first, 0.50, 0.18).alpha()
            << "size" << first.size();
    if (!colors.value(QStringLiteral("topRedderThanBottom")).toBool())
        fail("top must stay redder than bottom");
    if (!colors.value(QStringLiteral("bottomBluerThanTop")).toBool())
        fail("bottom must stay bluer than top");

    if (!colors.value(QStringLiteral("rightYellowerThanLeft")).toBool()
        || !colors.value(QStringLiteral("highlightTopLeft")).toBool())
        fail("horizontal or highlight direction changed");

    QJsonObject motion;
    if (app.arguments().contains("--motion")) {
        QEventLoop idle;
        QTimer::singleShot(1000,&idle,&QEventLoop::quit);
        const auto beforeIdle = std::clock();
        idle.exec();
        const auto afterIdle = std::clock();
        timer.restart();
        constexpr int frames = 24;
        for (int n=0;n<frames;++n) {
            const QImage frame = renderer.renderPanel(card.translated(0,4*(n+1)),22,shape);
            if (frame.isNull() || renderer.usedGpu()!=gpuPass) fail("scroll backend changed");
        }
        motion.insert("scrollWallMs",timer.elapsed());
        motion.insert("scrollFrames",frames);
        motion.insert("scrollCpuMs",1000.*(std::clock()-afterIdle)/CLOCKS_PER_SEC);
        motion.insert("idleCpuMsPerSecond",1000.*(afterIdle-beforeIdle)/CLOCKS_PER_SEC);
    }

    const QSize fieldPixels = card.size() * dpr;
    timer.restart();
    const QImage brute = bruteShapeField(shape, fieldPixels, dpr, 128.0);
    const qint64 brute128Ms = timer.elapsed();
    timer.restart();
    const QImage brute48 = bruteShapeField(shape, fieldPixels, dpr, 48.0);
    const qint64 brute48Ms = timer.elapsed();

    timer.restart();
    const QImage pruned = LiquidOpticsDetail::shapeField(shape, fieldPixels, dpr);
    const qint64 prunedMs = timer.elapsed();
    int sdfMismatches = 0;
    for (int y = 0; y < fieldPixels.height(); ++y) {
        const auto *a = reinterpret_cast<const QRgb *>(brute48.constScanLine(y));
        const auto *b = reinterpret_cast<const QRgb *>(pruned.constScanLine(y));
        for (int x = 0; x < fieldPixels.width(); ++x) {
            if (qRed(a[x]) != qRed(b[x]) || qGreen(a[x]) != qGreen(b[x]) || qBlue(a[x]) != qBlue(b[x]))
                ++sdfMismatches;
        }
    }
    if (sdfMismatches != 0) fail("pruned shapeField must match brute SDF");

    QJsonObject report{
        {"phase", gpuPass ? QStringLiteral("gpu") : QStringLiteral("cpu")},
        {"usedGpu", renderer.usedGpu()},
        {"dpr", dpr},
        {"firstBakeMs", firstMs},
        {"repeatMeanMs", repeatMean},
        {"shapeFieldBrute128Ms", brute128Ms},
        {"shapeFieldBrute48Ms", brute48Ms},
        {"shapeFieldPrunedMs", prunedMs},
        {"sdfMismatches", sdfMismatches},
        {"vertices", shape.toFillPolygon().size()},
        {"signature", colors},
        {"when", QDateTime::currentDateTime().toString(Qt::ISODate)},
    };

    if (!motion.isEmpty()) report.insert("motion",motion);
    const QString outDir = qEnvironmentVariable("LQUI_V6_BENCH_DIR", QDir::tempPath());
    QDir().mkpath(outDir);
    const QString tag = gpuPass ? QStringLiteral("gpu") : QStringLiteral("cpu");
    const QString jsonPath = outDir + QStringLiteral("/lqui-v6-") + tag + QStringLiteral(".json");
    QFile json(jsonPath);
    if (!json.open(QIODevice::WriteOnly | QIODevice::Truncate)) fail("cannot write bench json");
    json.write(QJsonDocument(report).toJson());
    first.save(outDir + QStringLiteral("/lqui-v6-") + tag + QStringLiteral(".png"));

    qInfo() << "V6" << tag
            << "firstBakeMs" << firstMs
            << "repeatMeanMs" << repeatMean
            << "shapeFieldBrute128Ms" << brute128Ms
            << "shapeFieldPrunedMs" << prunedMs
            << "top" << colors.value(QStringLiteral("top"))
            << "bottom" << colors.value(QStringLiteral("bottom"))
            << "highlightTopLeft" << colors.value(QStringLiteral("highlightTopLeft"));
    return 0;
}
