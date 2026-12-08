#pragma once
#include <QPainterPath>
#include <cmath>

namespace GlassCorners {
// GlassFinish uses a 1.45r corner span for exponent 3 to preserve the
// apparent radius on the diagonal. Keep circular defaults at their old size.
inline qreal span(const QSizeF &size, qreal radius, qreal exponent)
{
    const qreal scale = 1 + .45 * qBound(0., exponent - 2., 1.);
    return qBound(0., radius * scale, qMin(size.width(), size.height()) / 2);
}

inline QPainterPath path(const QRectF &rect, qreal radius, qreal exponent = 3.)
{
    QPainterPath path;
    if (rect.isEmpty()) return path;
    const qreal s = span(rect.size(), radius, exponent);
    if (s == 0 || exponent == 2.) {
        path.addRoundedRect(rect, s, s);
        return path;
    }
    const QPointF centres[] = {{rect.right()-s, rect.top()+s}, {rect.right()-s, rect.bottom()-s},
                               {rect.left()+s, rect.bottom()-s}, {rect.left()+s, rect.top()+s}};
    constexpr int steps = 16;
    for (int corner = 0; corner < 4; ++corner) {
        for (int i = 0; i <= steps; ++i) {
            const int step = corner % 2 ? i : steps-i;
            const qreal angle = M_PI_2 * step / steps;
            const qreal x = step == steps ? 0. : std::pow(std::cos(angle), 2./exponent);
            const qreal y = std::pow(std::sin(angle), 2./exponent);
            const QPointF point = centres[corner] + QPointF((corner < 2 ? s : -s)*x,
                                                             (corner == 0 || corner == 3 ? -s : s)*y);
            if (corner == 0 && i == 0) path.moveTo(point);
            else path.lineTo(point);
        }
    }
    path.closeSubpath();
    return path;
}
}
