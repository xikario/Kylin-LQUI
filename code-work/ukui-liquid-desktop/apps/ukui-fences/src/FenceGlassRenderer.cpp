#include "FenceGlassRenderer.h"
#include "FenceMaterial.h"
#include "../../../shared/effects/EffectsPolicy.h"
#include "../../../shared/liquid-glass/src/CohesiveGlass.h"
FenceGlassRenderer::FenceGlassRenderer(){CohesiveGlass::configure(m_renderer);}
FenceGlassRenderer::~FenceGlassRenderer()=default;
void FenceGlassRenderer::setWallpaper(const QImage &source){m_renderer.setWallpaper(source);}
void FenceGlassRenderer::setPreparedWallpaper(const LiquidMaterial::Prepared &material){m_renderer.setPreparedWallpaper(material);}
QImage FenceGlassRenderer::renderPanel(const QRect &rect,qreal radius,const QPainterPath &shape){return m_renderer.renderPanel(rect,radius,shape);}

void FenceGlassRenderer::setReadingSurface(bool enabled, const QColor &wallpaperColor)
{
    const bool light = LquiEffects::lightGlass();
    if (enabled) FenceMaterial::configure(m_renderer, GlassFinish::scrim(), wallpaperColor, light);
    else {
        CohesiveGlass::configure(m_renderer); // the monitor shares this renderer
        m_renderer.setLightSurface(light ? 1.0 : 0.0);
    }
}
