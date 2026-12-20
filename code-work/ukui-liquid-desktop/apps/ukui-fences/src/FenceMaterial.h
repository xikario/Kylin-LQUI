#pragma once
#include "GlassFinish.h"
#include "../../../shared/liquid-glass/src/CohesiveGlass.h"

// Both the settings sample and the desktop consume this policy. The balanced
// preset is the previous production material. Preserve the reading-surface
// luminance guard, even when the user wants more wallpaper detail.
namespace FenceMaterial {
constexpr qreal Radius = 28.; // also FENCE_RADIUS in fence_studio.py
inline void configure(LiquidOpticsRenderer &renderer, GlassFinish::Scrim preset, const QColor &tint, bool lightGlass = false)
{
    CohesiveGlass::configure(renderer);
    renderer.setGrain(false);
    renderer.setPreciseCorners(true);
    renderer.setAdaptiveSmoke(!lightGlass);
    renderer.setLightSurface(lightGlass ? 1.0 : 0.0);
    renderer.setAmbientTint(tint, lightGlass ? .05 : .07);
    switch (preset) {
    case GlassFinish::Scrim::Readable:
        renderer.setOptics(2.4, .73, .34, 1.0);
        renderer.setMaterial(0., .75);
        break;
    case GlassFinish::Scrim::Balanced: break;
    case GlassFinish::Scrim::Transparent:
        renderer.setOptics(3., .48, .60, 1.06);
        renderer.setMaterial(.28, .96);
        break;
    case GlassFinish::Scrim::Subtle:
        renderer.setOptics(2., .40, .52, 1.02);
        renderer.setMaterial(.54, .78);
        break;
    }
}
}
