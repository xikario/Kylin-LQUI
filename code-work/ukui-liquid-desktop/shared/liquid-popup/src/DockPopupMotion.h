#pragma once
#include <QWidget>
#include "../../effects/EffectsPolicy.h"
#include "PopupStyle.h"
#include <QtMath>
#include <cmath>

// Fade the cached surface at its final position. Repeated X11 move/shape
// updates stall the compositor on the target GPU, even without repainting.
namespace DockPopupMotion {
constexpr int OpenMs=PopupStyle::OpenMs,CloseMs=PopupStyle::CloseMs;
inline int scaled(int ms){return qRound(ms*LquiEffects::motionScale());}
inline void applyPaintTransform(QPainter &p, const QRectF &rect, int edge, qreal progress) {
    if (!(progress > 0. && progress < .999) || LquiEffects::level() != LquiEffects::Level::Full
        || LquiEffects::reducedMotion()) return;
    const qreal eased = 1. - std::pow(1. - qBound(0., progress, 1.), 3);
    const qreal scale = .978 + .022 * eased;
    const qreal dy = (1. - eased) * (edge == 2 ? -4. : 4.);
    const QPointF center = rect.center();
    p.translate(center.x(), center.y() + dy);
    p.scale(scale, scale);
    p.translate(-center);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
}

inline void apply(QWidget *window,qreal progress) {
    window->setWindowOpacity(qBound(0.,progress,1.));
    if (progress >= .999 || (LquiEffects::level() == LquiEffects::Level::Full && !LquiEffects::reducedMotion()))
        window->update();
}
// Older callers also supply their opening geometry and dock edge.
inline void apply(QWidget *window,const QRect &,int,qreal progress) {
    apply(window,progress);
}
}
