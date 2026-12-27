#include "ShapeField.h"
#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QPainterPath>
#include <cstdlib>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QPainterPath path;
    const int teeth = 32;
    path.moveTo(0, 0);
    for (int i = 0; i <= teeth; ++i) path.lineTo(i * 10, (i % 2) ? 12 : 0);
    for (int i = 1; i <= teeth; ++i) path.lineTo(teeth * 10 - ((i % 2) ? 14 : 0), i * 6);
    for (int i = 1; i <= teeth; ++i) path.lineTo(teeth * 10 - i * 10, teeth * 6 - ((i % 2) ? 11 : 0));
    for (int i = 1; i < teeth; ++i) path.lineTo((i % 2) ? 13 : 0, teeth * 6 - i * 6);
    path.closeSubpath();
    const int vertices = path.toFillPolygon().size();
    if (vertices < 60) { qCritical() << "need 60+ vertices" << vertices; return 1; }
    const QSize pixels(360, 240);
    QElapsedTimer timer;
    timer.start();
    const QImage brute = LiquidOpticsDetail::shapeFieldBrute(path, pixels, 1.0);
    const qint64 bruteMs = timer.elapsed();
    timer.restart();
    const QImage pruned = LiquidOpticsDetail::shapeField(path, pixels, 1.0);
    const qint64 prunedMs = timer.elapsed();
    int mismatches = 0, maxDelta = 0;
    for (int y = 0; y < pixels.height(); ++y) {
        const auto *a = reinterpret_cast<const QRgb *>(brute.constScanLine(y));
        const auto *b = reinterpret_cast<const QRgb *>(pruned.constScanLine(y));
        for (int x = 0; x < pixels.width(); ++x) {
            if (a[x] != b[x]) {
                ++mismatches;
                maxDelta = qMax(maxDelta, qAbs(qRed(a[x]) - qRed(b[x])) + qAbs(qGreen(a[x]) - qGreen(b[x])));
            }
        }
    }
    if (mismatches != 0) {
        qCritical() << "SDF mismatch" << mismatches << "maxDelta" << maxDelta;
        return 2;
    }
    // Shift the outline across tile edges and outside the image, at fractional
    // and integer DPR, and use a hole with its own expanded edge bounds.
    path.translate(-12.5, 7.25);
    path.addEllipse(QRectF(101.25, 49.75, 88.5, 57));
    for (qreal dpr : {1.0, 1.5, 2.0}) {
        const QSize scaled = pixels * dpr;
        if (LiquidOpticsDetail::shapeFieldBrute(path, scaled, dpr)
                != LiquidOpticsDetail::shapeField(path, scaled, dpr)) {
            qCritical() << "SDF mismatch on translated outline with a hole, DPR" << dpr;
            return 3;
        }
    }
    qInfo() << "PASS shapeField tile buckets; vertices" << vertices
            << "bruteMs" << bruteMs << "prunedMs" << prunedMs
            << "speedup" << (prunedMs > 0 ? bruteMs / double(prunedMs) : 0);
    return 0;
}
