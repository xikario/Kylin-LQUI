#pragma once
#include <QPainterPath>
#include <QtMath>
#include <cmath>

namespace GlassCorners {
constexpr int kCornerCubicSegments = 6;

// Unit n=3 corner, from (1,0) to the diagonal. Knots at y=.25, .53 and
// cbrt(.5); handles follow the implicit tangent (-y²,x²). The six handle
// lengths solve zero initial curvature, equal signed curvature at both
// joins, and x³+y³=1 at the three midpoints. Reflect for the other half.
// Keep these coefficients in sync with popup_style.G2_HALF.
inline QPointF g2Control(int index) {
    static constexpr qreal half[][2] = {
        {1.0, 0.0}, {1.0, 0.0834061792379699}, {1.0, 0.1671037362877691},
        {0.9947643019740979, 0.25}, {0.9888439963651067, 0.34373558455663306},
        {0.9760479491894581, 0.43931729855183455}, {0.9476852231045627, 0.53},
        {0.9191131733009854, 0.6213519615267077}, {0.87250243379381, 0.7148986181743895},
        {0.7937005259840998, 0.7937005259840998}
    };
    const bool flip = index > 9;
    const auto &q = half[flip ? 18 - index : index];
    return flip ? QPointF(q[1], q[0]) : QPointF(q[0], q[1]);
}

inline qreal span(const QSizeF &size, qreal radius, qreal exponent)
{
    const qreal scale = 1.0 + 0.45 * qBound(0.0, exponent - 2.0, 1.0);
    return qBound(0.0, radius * scale, qMin(size.width(), size.height()) * 0.5);
}

inline QPointF superPoint(qreal u, qreal exponent)
{
    // Cosine reparameterization clusters samples near θ → 0, π/2 where n=3
    // derivatives change steeply: t(u) = 1/2 (1 - cos(π u)).
    const qreal t = 0.5 * (1.0 - std::cos(M_PI * qBound(0.0, u, 1.0)));
    const qreal theta = M_PI_2 * t;
    const qreal invExp = 2.0 / exponent;
    const qreal c = std::cos(theta);
    const qreal sn = std::sin(theta);
    return QPointF(c > 1e-12 ? std::pow(c, invExp) : 0.0,
                   sn > 1e-12 ? std::pow(sn, invExp) : 0.0);
}

inline QPainterPath path(const QRectF &rect, qreal radius, qreal exponent = 3.0)
{
    QPainterPath p;
    if (rect.isEmpty()) return p;

    const qreal s = span(rect.size(), radius, exponent);
    if (s <= 0.0 || qFuzzyCompare(exponent, 2.0)) {
        p.addRoundedRect(rect, s, s);
        return p;
    }

    const qreal l = rect.left(), r = rect.right(), t = rect.top(), b = rect.bottom();
    constexpr int segs = kCornerCubicSegments;

    auto appendCorner = [&](const QPointF &centre, qreal sx, qreal sy, bool reverse, bool firstCorner) {
        if (qFuzzyCompare(exponent, 3.0)) {
            auto control = [&](int i) {
                const QPointF q = g2Control(reverse ? 3*segs - i : i);
                return centre + QPointF(sx*q.x(), sy*q.y());
            };
            if (firstCorner) p.moveTo(control(0));
            else p.lineTo(control(0));
            for (int i = 0; i < 3*segs; i += 3)
                p.cubicTo(control(i+1), control(i+2), control(i+3));
            return;
        }
        // Non-design exponents retain the general interpolating approximation.
        auto eval = [&](qreal u) -> QPointF {
            const QPointF q = superPoint(reverse ? (1.0 - u) : u, exponent);
            return centre + QPointF(sx * q.x(), sy * q.y());
        };
        if (firstCorner) p.moveTo(eval(0.0));
        else p.lineTo(eval(0.0));
        for (int k = 0; k < segs; ++k) {
            const qreal u0 = qreal(k) / segs;
            const qreal u3 = qreal(k + 1) / segs;
            const QPointF P0 = eval(u0);
            const QPointF P1 = eval(u0 + (u3 - u0) / 3.0);
            const QPointF P2 = eval(u0 + (u3 - u0) * 2.0 / 3.0);
            const QPointF P3 = eval(u3);
            // Lagrange cubic through t = 0, 1/3, 2/3, 1.
            QPointF C1 = (-5.0 * P0 + 18.0 * P1 - 9.0 * P2 + 2.0 * P3) / 6.0;
            QPointF C2 = ( 2.0 * P0 -  9.0 * P1 + 18.0 * P2 - 5.0 * P3) / 6.0;
            if (k == 0) {
                if (reverse) C1.setY(P0.y());
                else C1.setX(P0.x());
            }
            if (k == segs - 1) {
                if (reverse) C2.setX(P3.x());
                else C2.setY(P3.y());
            }
            p.cubicTo(C1, C2, P3);
        }
    };

    // Clockwise: top-right → bottom-right → bottom-left → top-left.
    appendCorner(QPointF(r - s, t + s),  s, -s, true,  true);
    appendCorner(QPointF(r - s, b - s),  s,  s, false, false);
    appendCorner(QPointF(l + s, b - s), -s,  s, true,  false);
    appendCorner(QPointF(l + s, t + s), -s, -s, false, false);
    p.closeSubpath();
    return p;
}

} // namespace GlassCorners
