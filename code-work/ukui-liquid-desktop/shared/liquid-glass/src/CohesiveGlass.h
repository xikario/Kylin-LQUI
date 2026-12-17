#pragma once
#include "GlassCorners.h"
#include "LiquidOpticsRenderer.h"
#include "LiquidMaterial.h"
// One neutral optical family for the Dock, desktop cards, launcher and AI.
// Surfaces keep their own geometry and contrast policies; no rendering loop.
namespace CohesiveGlass {
// Dock recommendation: clear glass and a continuous specular rim, no lens
// displacement by default. Advanced refraction remains opt-in.
constexpr qreal Refraction=0.;
constexpr qreal Tint=.30;
constexpr qreal Highlight=.55;
constexpr qreal Chroma=1.05;
constexpr qreal Clarity=.18;
constexpr qreal Strength=1.;
constexpr qreal CardRadius=22.;
constexpr qreal DockRadius=24.;
constexpr qreal DesktopInset=4.;
// Taskbar popups (start menu, quick settings, calendar, AI station) share one
// shape and one material recipe; see shared/liquid-popup/src/PopupStyle.h.
constexpr qreal PopupRadius=24.;
constexpr qreal PopupBodyTone=.34;
inline void configure(LiquidOpticsRenderer &renderer){
    // Full panels use the original Snell offset, chromatic rim and caustics.
    // The low-height Dock explicitly selects its own finish at its call site;
    // applying that finish here zeroed refractionOffsetStrength everywhere.
    renderer.setCornerExponent(3.0);
    renderer.setGrain(true);
    renderer.setPreciseCorners(false);
    renderer.setAdaptiveSmoke(false);
    renderer.setAmbientTint({});
    renderer.setFinish(LiquidOpticsRenderer::Finish::Original);
    renderer.setOptics(3.5,.58,.55,1.1);
    renderer.setMaterial(0,1.0);
}
// The single popup glass: optics above plus adaptive smoke (bright backdrops
// get a reading veil) and the body tone the smoke has not already provided.
// Same recipe as the native glass bridge used by quick settings / calendar.
inline QImage renderPopup(LiquidOpticsRenderer &renderer,const QRect &rect,qreal radius=PopupRadius, bool adaptiveSmoke=true){
    renderer.setCornerExponent(3.0);
    renderer.setGrain(true);
    renderer.setPreciseCorners(false);
    renderer.setAmbientTint(renderer.sampledBackdropTint(rect), .06);
    renderer.setAdaptiveSmoke(adaptiveSmoke);
    QImage image=renderer.renderPanel(rect,radius);
    if(image.isNull())return image;
    const auto shape = GlassCorners::path(QRectF(QPointF(), QSizeF(rect.size())), radius);
    return LiquidMaterial::bodyTone(image,PopupBodyTone*(1-renderer.adaptiveSmokeAmount()),shape);
}
}
