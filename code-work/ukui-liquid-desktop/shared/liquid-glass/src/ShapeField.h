#pragma once
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QVector>
#include <cmath>

namespace LiquidOpticsDetail {
// Optical influence is negligible beyond this logical-pixel radius.
constexpr qreal kShapeFieldMaxDist = 48.0;

struct ShapeSegment {
    qreal x, y, dx, dy, invLen;
    qreal minX, maxX, minY, maxY;
};

inline QVector<ShapeSegment> shapeSegments(const QPainterPath &path)
{
    const QPolygonF polygon = path.toFillPolygon();
    QVector<ShapeSegment> segments;
    segments.reserve(polygon.size());
    for (int i = 0; i + 1 < polygon.size(); ++i) {
        const QPointF delta = polygon[i + 1] - polygon[i];
        const qreal length = QPointF::dotProduct(delta, delta);
        const qreal x0 = polygon[i].x(), y0 = polygon[i].y();
        const qreal x1 = x0 + delta.x(), y1 = y0 + delta.y();
        segments.append({x0, y0, delta.x(), delta.y(), length > 0 ? 1.0 / length : 0,
                         qMin(x0, x1), qMax(x0, x1), qMin(y0, y1), qMax(y0, y1)});
    }
    return segments;
}

inline QImage shapeMask(const QPainterPath &path, QSize pixels, qreal dpr)
{
    QImage mask(pixels, QImage::Format_ARGB32_Premultiplied);
    mask.fill(Qt::transparent);
    QPainter p(&mask);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(dpr, dpr);
    p.fillPath(path, Qt::white);
    return mask;
}

inline QRgb encodeDistance(qreal distanceSquared, int alpha, qreal maxDist)
{
    const qreal distance = std::sqrt(qMin(distanceSquared, maxDist * maxDist)) * (alpha >= 128 ? -1 : 1);
    const int encoded = qBound(0, qRound(32768 + distance * 64), 65535);
    return qRgb(encoded / 256, encoded % 256, alpha);
}

inline QImage shapeFieldBrute(const QPainterPath &path, QSize pixels, qreal dpr)
{
    if (path.isEmpty()) return {};
    const QImage mask = shapeMask(path, pixels, dpr);
    const auto segments = shapeSegments(path);
    QImage field(pixels, QImage::Format_RGB32);
    const qreal maxDistSq = kShapeFieldMaxDist * kShapeFieldMaxDist;
    for (int y = 0; y < pixels.height(); ++y) {
        auto *out = reinterpret_cast<QRgb *>(field.scanLine(y));
        const auto *coverage = reinterpret_cast<const QRgb *>(mask.constScanLine(y));
        for (int x = 0; x < pixels.width(); ++x) {
            const qreal px = (x + 0.5) / dpr, py = (y + 0.5) / dpr;
            qreal distanceSquared = maxDistSq;
            for (const auto &edge : segments) {
                const qreal ox = px - edge.x, oy = py - edge.y;
                const qreal t = qBound(0.0, (ox * edge.dx + oy * edge.dy) * edge.invLen, 1.0);
                const qreal nx = ox - t * edge.dx, ny = oy - t * edge.dy;
                distanceSquared = qMin(distanceSquared, nx * nx + ny * ny);
            }
            out[x] = encodeDistance(distanceSquared, qAlpha(coverage[x]), kShapeFieldMaxDist);
        }
    }
    return field;
}

inline QImage shapeField(const QPainterPath &path, QSize pixels, qreal dpr)
{
    if (path.isEmpty() || pixels.isEmpty() || dpr <= 0) return {};
    const QImage mask = shapeMask(path, pixels, dpr);
    const auto segments = shapeSegments(path);
    QImage field(pixels, QImage::Format_RGB32);
    const qreal maxDist = kShapeFieldMaxDist;
    const qreal maxDistSq = maxDist * maxDist;
    const int tile = qMax(1, qRound(16 * dpr));
    const int columns = 1 + (pixels.width() - 1) / tile;
    const int rows = 1 + (pixels.height() - 1) / tile;
    QVector<QVector<const ShapeSegment *>> buckets(columns * rows);
    for (const auto &edge : segments) {
        // Only tiles intersecting the segment's expanded bounds can contain
        // pixel centres closer than the encoded distance cap.
        const auto tileIndex = [tile, dpr](qreal logical, int count) {
            return int(qBound(0.0, logical * dpr / tile, qreal(count - 1)));
        };
        const int left = tileIndex(edge.minX - maxDist, columns);
        const int right = tileIndex(edge.maxX + maxDist, columns);
        const int top = tileIndex(edge.minY - maxDist, rows);
        const int bottom = tileIndex(edge.maxY + maxDist, rows);
        for (int ty = top; ty <= bottom; ++ty)
            for (int tx = left; tx <= right; ++tx)
                buckets[ty * columns + tx].append(&edge);
    }
    for (int y = 0; y < pixels.height(); ++y) {
        auto *out = reinterpret_cast<QRgb *>(field.scanLine(y));
        const auto *coverage = reinterpret_cast<const QRgb *>(mask.constScanLine(y));
        const qreal py = (y + 0.5) / dpr;
        for (int tx = 0; tx < columns; ++tx) {
            const auto &edges = buckets.at((y / tile) * columns + tx);
            const int end = qMin((tx + 1) * tile, pixels.width());
            for (int x = tx * tile; x < end; ++x) {
                const qreal px = (x + 0.5) / dpr;
                qreal distanceSquared = maxDistSq;
                for (const auto *edge : edges) {
                    const qreal bx = qMax(0.0, qMax(edge->minX - px, px - edge->maxX));
                    const qreal by = qMax(0.0, qMax(edge->minY - py, py - edge->maxY));
                    if (bx * bx + by * by >= distanceSquared) continue;
                    const qreal ox = px - edge->x, oy = py - edge->y;
                    const qreal t = qBound(0.0, (ox * edge->dx + oy * edge->dy) * edge->invLen, 1.0);
                    const qreal nx = ox - t * edge->dx, ny = oy - t * edge->dy;
                    distanceSquared = qMin(distanceSquared, nx * nx + ny * ny);
                }
                out[x] = encodeDistance(distanceSquared, qAlpha(coverage[x]), maxDist);
            }
        }
    }
    return field;
}
}
