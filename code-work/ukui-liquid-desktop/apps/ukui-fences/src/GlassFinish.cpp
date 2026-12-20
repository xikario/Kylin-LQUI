#include "GlassFinish.h"
#include "../../../shared/liquid-glass/src/GlassCorners.h"
#include <QCache>
#include <QtGlobal>
#include <QPainter>
#include <cmath>
#include <atomic>
#include <utility>

namespace GlassFinish {
namespace {
constexpr int CELL = 16;            // device pixels per luma cell (1/16 downsample)
constexpr qreal MAX_SCRIM = 0.38;   // extra darkening on top of the shader's own veil
constexpr qreal FLOOR = 0.06;       // fraction of the cap kept on dark backdrops
std::atomic<int> current{int(Scrim::Balanced)};
}

ScrimCurve curve(Scrim preset)
{
    switch (preset) {
    case Scrim::Readable: return {0.72, 1.0};
    case Scrim::Transparent: return {0.22, 0.5};
    case Scrim::Subtle: return {0.15, 0.45};
    case Scrim::Balanced: break;
    }
    return {0.47, 0.75};
}

Scrim scrimFromIndex(int index)
{
    return index >= 0 && index <= 3 ? Scrim(index) : Scrim::Balanced;
}

Scrim scrim() { return Scrim(current.load()); }
void setScrim(Scrim preset) { current.store(int(preset)); }

qreal scrimAlpha(qreal luma, ScrimCurve c)
{
    const qreal x = qBound(0.0, luma, 1.0);
    const qreal s = qBound(0.01, c.strength, 0.99);
    // Schlick bias: passes through (0,0), (0.5,s) and (1,1) without overshoot.
    const qreal biased = x / (x + (1.0 - x) * (1.0 - s) / s);
    return MAX_SCRIM * c.cap * qMax(FLOOR, biased);
}

QVector<qreal> cellLuma(const QImage &source, QSize *cells)
{
    const QImage image = source.format() == QImage::Format_ARGB32_Premultiplied
        ? source : source.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int cw = qMax(1, (image.width() + CELL - 1) / CELL);
    const int ch = qMax(1, (image.height() + CELL - 1) / CELL);
    QVector<qreal> luma(cw * ch, 0), weight(cw * ch, 0);
    for (int y = 0; y < image.height(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        const int row = (y / CELL) * cw;
        for (int x = 0; x < image.width(); ++x) {
            const QRgb p = line[x];
            // Premultiplied channels sum to alpha-weighted luma directly.
            luma[row + x / CELL] += (0.2126 * qRed(p) + 0.7152 * qGreen(p) + 0.0722 * qBlue(p)) / 255.0;
            weight[row + x / CELL] += qAlpha(p) / 255.0;
        }
    }
    QVector<qreal> raw(cw * ch, 0);
    for (int i = 0; i < raw.size(); ++i) raw[i] = weight[i] > 0 ? luma[i] / weight[i] : 0;
    // 3x3 1:2:1 kernel, edge-clamped, skipping empty cells.
    QVector<qreal> smooth(cw * ch, 0);
    static constexpr int k[3] = {1, 2, 1};
    for (int y = 0; y < ch; ++y)
        for (int x = 0; x < cw; ++x) {
            qreal sum = 0, total = 0;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    const int i = qBound(0, y + dy, ch - 1) * cw + qBound(0, x + dx, cw - 1);
                    if (weight[i] <= 0) continue;
                    const qreal w = k[dy + 1] * k[dx + 1] * weight[i];
                    sum += raw[i] * w; total += w;
                }
            smooth[y * cw + x] = total > 0 ? sum / total : 0;
        }
    if (cells) *cells = QSize(cw, ch);
    return smooth;
}

QImage withScrim(const QImage &source, Scrim preset)
{
    if (source.isNull()) return source;
    QImage image = source.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(source.devicePixelRatio());
    QSize cells;
    const QVector<qreal> luma = cellLuma(image, &cells);
    const ScrimCurve c = curve(preset);
    // Transmission (1-alpha) per cell in 1/256 steps, bilinear between centres.
    QVector<int> keep(luma.size());
    for (int i = 0; i < luma.size(); ++i) keep[i] = qRound(256 * (1.0 - scrimAlpha(luma[i], c)));
    const int cw = cells.width(), ch = cells.height();
    QVector<int> row(cw);
    for (int y = 0; y < image.height(); ++y) {
        const qreal fy = qBound(0.0, (y + 0.5) / CELL - 0.5, qreal(ch - 1));
        const int y0 = int(fy), y1 = qMin(y0 + 1, ch - 1);
        const int ty = qRound((fy - y0) * 256);
        for (int x = 0; x < cw; ++x)
            row[x] = (keep[y0 * cw + x] * (256 - ty) + keep[y1 * cw + x] * ty) >> 8;
        auto *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const QRgb p = line[x];
            if (!qAlpha(p)) continue;
            const qreal fx = qBound(0.0, (x + 0.5) / CELL - 0.5, qreal(cw - 1));
            const int x0 = int(fx), x1 = qMin(x0 + 1, cw - 1);
            const int tx = qRound((fx - x0) * 256);
            const int t = (row[x0] * (256 - tx) + row[x1] * tx) >> 8;
            // Darkening premultiplied RGB never exceeds alpha, so coverage is kept.
            line[x] = qRgba((qRed(p) * t) >> 8, (qGreen(p) * t) >> 8, (qBlue(p) * t) >> 8, qAlpha(p));
        }
    }
    return image;
}

QPainterPath squirclePath(const QRectF &rect, qreal radius)
{
    // Pointer paints and desklet clips reuse the outline built for this geometry.
    static thread_local QCache<QVector<qint64>, QPainterPath> outlines(128);
    const QVector<qint64> key{
        qRound64(rect.x() * 100.0), qRound64(rect.y() * 100.0),
        qRound64(rect.width() * 100.0), qRound64(rect.height() * 100.0),
        qRound64(radius * 100.0)
    };
    if (const auto *cached = outlines.object(key)) return *cached;
    const auto path = GlassCorners::path(rect, radius);
    outlines.insert(key, new QPainterPath(path));
    return path;
}

QImage withEdge(const QImage &source, const QPainterPath &outline, bool clip, qreal radius, bool lightGlass)
{
    if (source.isNull() || outline.isEmpty()) return source;
    QImage image = source.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(source.devicePixelRatio());
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing, true);
    if (clip) {
        QImage mask(image.size(), QImage::Format_ARGB32_Premultiplied);
        mask.setDevicePixelRatio(image.devicePixelRatio());
        mask.fill(Qt::transparent);
        {
            QPainter m(&mask);
            m.setRenderHint(QPainter::Antialiasing, true);
            m.fillPath(outline, Qt::white);
        }
        p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        p.drawImage(0, 0, mask);
    }
    // Reuse the source alpha; do not clip again with Qt's low-precision path.
    p.setCompositionMode(QPainter::CompositionMode_SourceAtop);
    const QRectF bounds = outline.boundingRect();
    QLinearGradient light(bounds.topLeft(), bounds.bottomRight());
    if (lightGlass) {
        light.setColorAt(0.0, QColor(255, 255, 255, 185));
        light.setColorAt(0.45, QColor(255, 255, 255, 105));
        light.setColorAt(1.0, QColor(255, 255, 255, 78));
    } else {
        light.setColorAt(0.0, QColor(255, 255, 255, 52));
        light.setColorAt(0.45, QColor(255, 255, 255, 22));
        light.setColorAt(1.0, QColor(255, 255, 255, 18));
    }
    // The shaped stroke is centered on the boundary, not inset. SourceAtop
    // discards its outer half, leaving one logical pixel of inner highlight.
    const qreal stroke = radius > 0.0 ? 1.0 : 2.0;
    p.setPen(QPen(QBrush(light), stroke, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    if (radius > 0.0) {
        if (lightGlass) {
            // Subtle outer dark hairline keeps light clear glass distinct over bright wallpapers.
            p.setPen(QPen(QColor(15, 28, 42, 36), 1.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPath(GlassCorners::path(bounds.adjusted(0.5, 0.5, -0.5, -0.5),
                                          qMax(1.0, radius - 0.5)));
            p.setPen(QPen(QBrush(light), 1.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPath(GlassCorners::path(bounds.adjusted(1.5, 1.5, -1.5, -1.5),
                                          qMax(1.0, radius - 1.5)));
        } else {
            p.drawPath(GlassCorners::path(bounds.adjusted(0.5, 0.5, -0.5, -0.5),
                                          qMax(1.0, radius - 0.5)));
        }
    } else {
        p.drawPath(outline);
    }
    return image;
}

QImage withElevation(const QImage &source, const QPainterPath &outline, qreal taper)
{
    if (source.isNull() || outline.isEmpty()) return source;
    const QRectF bounds = outline.boundingRect();
    const qreal bottom = bounds.bottom();
    const qreal margin = source.height() / source.devicePixelRatioF() - bottom;
    const qreal depth = qMin(2.0, margin / 2);
    if (depth <= 0) return source;

    QImage image = source.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.setCompositionMode(QPainter::CompositionMode_DestinationOver);
    if (taper > 0.0 && bounds.width() > 0.0) {
        // Fade towards both corners instead of ending in a horizontal step.
        const qreal reach = qMin(bounds.width()*.49, taper*1.45);
        const qreal step = 1./source.devicePixelRatioF();
        for (qreal y=0; y<depth; y+=step) {
            QLinearGradient edge(bounds.left(),0,bounds.right(),0);
            const QColor ink(0,0,0,qRound(32*qMax(0.,1.-(y+.5*step)/depth)));
            const qreal t=reach/bounds.width();
            edge.setColorAt(0,Qt::transparent);edge.setColorAt(t,ink);
            edge.setColorAt(1-t,ink);edge.setColorAt(1,Qt::transparent);
            p.fillRect(QRectF(bounds.left(),bottom+y,bounds.width(),qMin(step,depth-y)),edge);
        }
        p.end();
        return image;
    }
    p.setClipRect(QRectF(bounds.left(), bottom, bounds.width(), depth));
    QLinearGradient fade(0, bottom, 0, bottom + depth);
    fade.setColorAt(0, QColor(0, 0, 0, 36));
    fade.setColorAt(1, Qt::transparent);
    // The translated lower rim tapers the ends of the contact shadow.
    p.fillPath(outline.translated(0, depth), fade);
    return image;
}

const QVector<qint8> &grainTile()
{
    static const QVector<qint8> tile = [] {
        QVector<qint8> values(GRAIN_TILE * GRAIN_TILE);
        quint32 state = 0x9e3779b9u;
        for (int i = 0; i < values.size(); i += 2) {
            state = state * 1664525u + 1013904223u;
            const qint8 v = qint8(int(state >> 24) % (GRAIN_LEVELS + 1));
            // Antithetic pairs make the tile exactly zero-mean before RGB
            // clamping; black/white limits can still slightly bias the output.
            values[i] = v;
            values[i + 1] = qint8(-v);
        }
        // Shuffle pairs apart so +/- neighbours do not form a visible pattern.
        for (int i = values.size() - 1; i > 0; --i) {
            state = state * 1664525u + 1013904223u;
            std::swap(values[i], values[int((state >> 8) % quint32(i + 1))]);
        }
        return values;
    }();
    return tile;
}

QImage withGrain(const QImage &source)
{
    if (source.isNull()) return source;
    QImage image = source.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(source.devicePixelRatio());
    const QVector<qint8> &tile = grainTile();
    for (int y = 0; y < image.height(); ++y) {
        auto *row = reinterpret_cast<QRgb *>(image.scanLine(y));
        const qint8 *noise = tile.constData() + (y % GRAIN_TILE) * GRAIN_TILE;
        for (int x = 0; x < image.width(); ++x) {
            const QRgb px = row[x];
            const int a = qAlpha(px);
            if (!a) continue;
            const int d = noise[x % GRAIN_TILE] * a / 255;
            if (!d) continue;
            row[x] = qRgba(qBound(0, qRed(px) + d, a), qBound(0, qGreen(px) + d, a), qBound(0, qBlue(px) + d, a), a);
        }
    }
    return image;
}
}
