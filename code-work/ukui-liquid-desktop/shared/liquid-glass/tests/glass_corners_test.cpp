#include "GlassCorners.h"
#include <QDebug>
#include <QPainterPath>
#include <QtMath>
#include <cmath>
#include <cstdlib>

static void check(bool pass, const char *message)
{
    if (!pass) { qCritical() << message; std::exit(1); }
}

static QPointF cubicPoint(const QPointF &p0, const QPointF &c1, const QPointF &c2,
                          const QPointF &p3, qreal t)
{
    const qreal u = 1.0 - t;
    return u*u*u*p0 + 3.0*u*u*t*c1 + 3.0*u*t*t*c2 + t*t*t*p3;
}

static qreal superellipseDistance(const QPointF &local, qreal s, qreal n)
{
    const qreal x = std::abs(local.x());
    const qreal y = std::abs(local.y());
    const qreal f = std::pow(x, n) + std::pow(y, n) - std::pow(s, n);
    const qreal gx = n * (x > 1e-18 ? std::pow(x, n - 1.0) : 0.0);
    const qreal gy = n * (y > 1e-18 ? std::pow(y, n - 1.0) : 0.0);
    const qreal g = std::hypot(gx, gy);
    return g > 1e-18 ? std::abs(f) / g : std::abs(f);
}

int main()
{
    qreal worst = 0;
    for (qreal radius : {16.0, 18.0, 24.0, 32.0}) {
        const QRectF rect(0, 0, 240, 160);
        const QPainterPath path = GlassCorners::path(rect, radius, 3.0);
        const qreal s = GlassCorners::span(rect.size(), radius, 3.0);
        const QPointF centres[] = {
            {rect.right() - s, rect.top() + s},
            {rect.right() - s, rect.bottom() - s},
            {rect.left() + s, rect.bottom() - s},
            {rect.left() + s, rect.top() + s}
        };
        const qreal signs[][2] = {{s, -s}, {s, s}, {-s, s}, {-s, -s}};
        const bool reverse[] = {true, false, true, false};

        QPointF current;
        int corner = 0;
        int cubicsInCorner = 0;
        int cubicIndex = 0;
        qreal scanned = 0, previousCurvature = 0;
        QPointF previousTangent;
        const auto cross = [](QPointF a, QPointF b) { return a.x()*b.y() - a.y()*b.x(); };
        const auto norm = [](QPointF p) { return std::hypot(p.x(), p.y()); };
        for (int i = 0; i < path.elementCount(); ++i) {
            const auto e = path.elementAt(i);
            if (e.type == QPainterPath::MoveToElement || e.type == QPainterPath::LineToElement) {
                current = QPointF(e.x, e.y);
                continue;
            }
            if (e.type != QPainterPath::CurveToElement) continue;
            check(corner < 4, "unexpected extra cubic");
            const QPointF c1(e.x, e.y);
            const QPointF c2(path.elementAt(i + 1).x, path.elementAt(i + 1).y);
            const QPointF p3(path.elementAt(i + 2).x, path.elementAt(i + 2).y);
            const QPointF u = c1-current, v = p3-c2, middle = c2-c1;
            check(norm(u)>0 && norm(v)>0, "non-degenerate handles");
            const qreal k0 = 2*cross(u,middle)/(3*std::pow(norm(u),3));
            const qreal k1 = 2*cross(middle,v)/(3*std::pow(norm(v),3));
            if (cubicsInCorner) {
                check(norm(u/norm(u)-previousTangent)<1e-9, "G1: tangents must agree");
                check(std::abs(k0-previousCurvature)<1e-9, "G2: signed curvature must agree");
            } else check(std::abs(k0)<1e-9, "G2: flat start");
            if (cubicsInCorner == GlassCorners::kCornerCubicSegments-1)
                check(std::abs(k1)<1e-9, "G2: flat end");
            previousCurvature = k1;
            previousTangent = v/norm(v);
            if (cubicsInCorner == 0) {
                if (reverse[corner])
                    check(qFuzzyIsNull(c1.y() - current.y()), "start tangent horizontal");
                else
                    check(qFuzzyIsNull(c1.x() - current.x()), "start tangent vertical");
            }
            if (cubicsInCorner == GlassCorners::kCornerCubicSegments - 1) {
                if (reverse[corner])
                    check(qFuzzyIsNull(c2.x() - p3.x()), "end tangent vertical");
                else
                    check(qFuzzyIsNull(c2.y() - p3.y()), "end tangent horizontal");
            }
            for (int sample = 0; sample <= 80; ++sample) {
                const QPointF pt = cubicPoint(current, c1, c2, p3, sample / 80.0);
                const QPointF local((pt.x() - centres[corner].x()) * s / signs[corner][0],
                                    (pt.y() - centres[corner].y()) * s / signs[corner][1]);
                scanned = qMax(scanned, superellipseDistance(local, s, 3.0));
            }
            current = p3;
            ++cubicsInCorner;
            ++cubicIndex;
            i += 2;
            if (cubicsInCorner == GlassCorners::kCornerCubicSegments) {
                cubicsInCorner = 0;
                ++corner;
            }
        }
        check(cubicIndex == 4 * GlassCorners::kCornerCubicSegments, "each corner uses six cubics");
        check(scanned < 0.0001, "max geometric error must be < 0.0001 px");
        worst = qMax(worst, scanned);
        qInfo().noquote() << QStringLiteral("radius %1 span %2 max geometric error %3 px")
                                .arg(radius).arg(s).arg(scanned, 0, 'f', 6);
    }
    qInfo().noquote() << QStringLiteral("PASS GlassCorners G2 cubics, worst error %1 px (< 0.0001)")
                            .arg(worst, 0, 'f', 6);
    return 0;
}
