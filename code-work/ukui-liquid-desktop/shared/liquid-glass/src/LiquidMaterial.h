#pragma once
#include <QImage>
#include <QSize>
#include <QPainter>
#include <QPainterPath>

namespace LiquidMaterial {
// Bounded 16x16 Rec.601 luminance sampling for one-shot backdrop polarity decisions.
inline qreal sampleImageLuminance(const QImage &src)
{
    if (src.isNull()) return 0.0;
    const QImage img = (src.format() == QImage::Format_ARGB32
                        || src.format() == QImage::Format_ARGB32_Premultiplied
                        || src.format() == QImage::Format_RGB32)
        ? src : src.convertToFormat(QImage::Format_ARGB32);
    const int w = img.width(), h = img.height();
    if (w < 1 || h < 1) return 0.0;
    constexpr int grid = 16;
    const bool premul = img.format() == QImage::Format_ARGB32_Premultiplied;
    qreal sum = 0.0;
    int count = 0;
    for (int gy = 0; gy < grid; ++gy) {
        const int py = qBound(0, (gy * h) / grid + h / (grid * 2), h - 1);
        const auto *row = reinterpret_cast<const QRgb *>(img.constScanLine(py));
        for (int gx = 0; gx < grid; ++gx) {
            const int px = qBound(0, (gx * w) / grid + w / (grid * 2), w - 1);
            const QRgb pxVal = row[px];
            const int a = qAlpha(pxVal);
            if (a <= 0) continue;
            qreal r = qRed(pxVal), g = qGreen(pxVal), b = qBlue(pxVal);
            if (premul && a < 255) {
                const qreal inv = 255.0 / a;
                r = qMin(255.0, r * inv);
                g = qMin(255.0, g * inv);
                b = qMin(255.0, b * inv);
            }
            sum += (0.299 * r + 0.587 * g + 0.114 * b) / 255.0;
            ++count;
        }
    }
    return count > 0 ? sum / count : 0.0;
}
// A uniform reading veil in the body, smoothly removed at the optical rim.
// Unlike a per-pixel brightness cap this preserves colour and local detail;
// alpha coverage and the Snell highlights remain owned by the renderer.
inline QImage bodyTone(const QImage &source,qreal amount,const QPainterPath &outline,qreal rim=8,const QColor &color=Qt::black)
{
    if(source.isNull() || amount<=0)return source;
    rim=qMin(rim,qMin(source.width(),source.height())/source.devicePixelRatio()*.08);
    const int r=color.red(), g=color.green(), b=color.blue();
    QImage tone(source.size(),QImage::Format_ARGB32_Premultiplied);tone.setDevicePixelRatio(source.devicePixelRatio());tone.fill(Qt::transparent);
    {
        QPainter painter(&tone);painter.setRenderHint(QPainter::Antialiasing);painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.fillPath(outline,QColor(r,g,b,qRound(255*qBound(0.,amount,1.))));painter.setBrush(Qt::NoBrush);
        for(int step=12;step>=0;--step){const qreal t=step/12.;
            painter.setPen(QPen(QColor(r,g,b,qRound(255*amount*t*t*(3-2*t))),qMax(.5,2*rim*t)));
            painter.drawPath(outline);
        }
    }
    QImage image=source.convertToFormat(QImage::Format_ARGB32_Premultiplied);image.setDevicePixelRatio(source.devicePixelRatio());
    QPainter painter(&image);painter.setCompositionMode(QPainter::CompositionMode_SourceAtop);painter.drawImage(QPoint(),tone);
    return image;
}
// Spatially varying readability veil computed on a low-resolution grid once at
// bake time. Preserves crystal-clear glass over compliant regions while smoothly
// lifting dark patches inside light cards (or calming bright patches inside dark
// cards) so local text contrast clears AAA/AA even across sharp interior edges.
inline QImage localReadabilityVeil(const QImage &source,const QPainterPath &outline,bool lightSurface,qreal baseAmount,qreal rim=8)
{
    if(source.isNull())return source;
    const QImage src=source.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int w=src.width(), h=src.height();
    if(w<4 || h<4)return bodyTone(src,baseAmount,outline,rim,lightSurface?QColor(246,250,255):QColor(11,20,32));
    constexpr int gw=24, gh=14;
    qreal raw[gh][gw];
    const qreal target = lightSurface ? 0.81 : 0.28;
    const qreal veilLuma = lightSurface ? 0.98 : 0.06;
    const qreal maxAlpha = lightSurface ? 0.90 : 0.85;
    for(int gy=0;gy<gh;++gy){
        const int y0=qBound(0,(gy*h)/gh,h-1), y1=qBound(y0,((gy+1)*h)/gh-1,h-1);
        for(int gx=0;gx<gw;++gx){
            const int x0=qBound(0,(gx*w)/gw,w-1), x1=qBound(x0,((gx+1)*w)/gw-1,w-1);
            qreal extreme=lightSurface?1.0:0.0;
            bool found=false;
            for(int sy=0;sy<3;++sy){
                const int py=y0+((y1-y0)*sy)/2;
                const auto *row=reinterpret_cast<const QRgb*>(src.constScanLine(py));
                for(int sx=0;sx<3;++sx){
                    const int px=x0+((x1-x0)*sx)/2;
                    const QRgb pxVal=row[px];
                    const int a=qAlpha(pxVal);
                    if(a<200)continue;
                    const qreal inv=a<255?(255.0/a):1.0;
                    const qreal r=qMin(255.0,qRed(pxVal)*inv), g=qMin(255.0,qGreen(pxVal)*inv), b=qMin(255.0,qBlue(pxVal)*inv);
                    const qreal luma=(0.299*r+0.587*g+0.114*b)/255.0;
                    if(!found){extreme=luma;found=true;}
                    else extreme=lightSurface?qMin(extreme,luma):qMax(extreme,luma);
                }
            }
            qreal need=baseAmount;
            if(found){
                if(lightSurface && extreme<target)
                    need=qMax(baseAmount,(target-extreme)/qMax(0.08,veilLuma-extreme));
                else if(!lightSurface && extreme>target)
                    need=qMax(baseAmount,(extreme-target)/qMax(0.08,extreme-veilLuma));
            }
            raw[gy][gx]=qBound(baseAmount,need,maxAlpha);
        }
    }
    // Gentle 3x3 dilation + smooth blur so local protection cushions sharp edges
    // cleanly without banding or hard rectangles.
    qreal dil[gh][gw], smooth[gh][gw];
    for(int gy=0;gy<gh;++gy)for(int gx=0;gx<gw;++gx){
        qreal peak=raw[gy][gx];
        for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx){
            const int ny=qBound(0,gy+dy,gh-1), nx=qBound(0,gx+dx,gw-1);
            peak=qMax(peak,raw[ny][nx]);
        }
        dil[gy][gx]=raw[gy][gx]*0.20+peak*0.80;
    }
    for(int gy=0;gy<gh;++gy)for(int gx=0;gx<gw;++gx){
        qreal sum=0., wt=0.;
        for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx){
            const int ny=qBound(0,gy+dy,gh-1), nx=qBound(0,gx+dx,gw-1);
            const qreal wxy=(dx==0?2.:1.)*(dy==0?2.:1.);
            sum+=dil[ny][nx]*wxy; wt+=wxy;
        }
        smooth[gy][gx]=qBound(baseAmount,qMax(raw[gy][gx],sum/wt),maxAlpha);
    }
    const QColor veilColor=lightSurface?QColor(246,250,255):QColor(11,20,32);
    QImage gridImg(gw,gh,QImage::Format_ARGB32_Premultiplied);
    for(int gy=0;gy<gh;++gy){
        auto *row=reinterpret_cast<QRgb*>(gridImg.scanLine(gy));
        for(int gx=0;gx<gw;++gx){
            const int a=qRound(255.0*smooth[gy][gx]);
            row[gx]=qRgba((veilColor.red()*a)/255,(veilColor.green()*a)/255,(veilColor.blue()*a)/255,a);
        }
    }
    QImage veil=gridImg.scaled(src.size(),Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
    veil.setDevicePixelRatio(src.devicePixelRatio());
    // Feather the veil smoothly away at the outer Snell optical rim.
    rim=qMin(rim,qMin(w,h)/src.devicePixelRatio()*.08);
    QImage rimMask(src.size(),QImage::Format_ARGB32_Premultiplied);
    rimMask.setDevicePixelRatio(src.devicePixelRatio());
    rimMask.fill(Qt::transparent);
    {
        QPainter mp(&rimMask);mp.setRenderHint(QPainter::Antialiasing);mp.setCompositionMode(QPainter::CompositionMode_Source);
        mp.fillPath(outline,Qt::white);mp.setBrush(Qt::NoBrush);
        for(int step=12;step>=0;--step){
            const qreal t=step/12.;
            mp.setPen(QPen(QColor(255,255,255,qRound(255*t*t*(3-2*t))),qMax(.5,2*rim*t)));
            mp.drawPath(outline);
        }
    }
    {
        QPainter vp(&veil);
        vp.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        vp.drawImage(QPoint(),rimMask);
    }
    QImage image=src;image.setDevicePixelRatio(source.devicePixelRatio());
    QPainter painter(&image);painter.setCompositionMode(QPainter::CompositionMode_SourceAtop);painter.drawImage(QPoint(),veil);
    return image;
}
// GUI-independent, bounded-resolution six-pass diffusion. Shared by all
// optical adapters; integer rounding and edge extension match the old output.
inline QImage diffuse(const QImage &source, QSize logical, int radius=2, int divisor=3)
{
    if (source.isNull()) return {};
    QImage a = source.scaled(qMax(1, logical.width()/divisor), qMax(1, logical.height()/divisor),
        Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
    QImage b(a.size(), a.format());
    for (int pass = 0; pass < 6; ++pass) {
        const bool horizontal = pass % 2 == 0;
        const int lines = horizontal ? a.height() : a.width();
        const int length = horizontal ? a.width() : a.height();
        for (int line = 0; line < lines; ++line) {
            auto pixel = [&](int position) {
                position = qBound(0, position, length-1);
                return reinterpret_cast<const QRgb *>(a.constScanLine(horizontal ? line : position))[horizontal ? position : line];
            };
            int r=0, g=0, blue=0;
            for (int k=-radius; k<=radius; ++k) { const QRgb c=pixel(k); r+=qRed(c); g+=qGreen(c); blue+=qBlue(c); }
            for (int position=0; position<length; ++position) {
                reinterpret_cast<QRgb *>(b.scanLine(horizontal ? line : position))[horizontal ? position : line]
                    = qRgb(r/(radius*2+1), g/(radius*2+1), blue/(radius*2+1));
                const QRgb old=pixel(position-radius), next=pixel(position+radius+1);
                r+=qRed(next)-qRed(old); g+=qGreen(next)-qGreen(old); blue+=qBlue(next)-qBlue(old);
            }
        }
        a.swap(b);
    }
    return a.scaled(source.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}
struct Prepared {
    QImage source, body, clear;
};
// GPU callers keep only the original; CPU fallback fills body/clear lazily.
inline void ensureDiffused(Prepared &material)
{
    if (material.source.isNull() || !material.body.isNull()) return;
    const qreal dpr=material.source.devicePixelRatio();
    const QSize logical(qMax(1,qRound(material.source.width()/dpr)),
                        qMax(1,qRound(material.source.height()/dpr)));
    material.body=diffuse(material.source,logical);
    material.clear=diffuse(material.source,logical,1,2);
    material.body.setDevicePixelRatio(1);
    material.clear.setDevicePixelRatio(1);
}
inline Prepared prepare(const QImage &source)
{
    Prepared material; material.source=source;
    return material;
}
inline Prepared prepareCpu(const QImage &source)
{
    Prepared material=prepare(source);
    ensureDiffused(material);
    return material;
}
}
