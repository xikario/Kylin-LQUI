#pragma once
#include "../../liquid-glass/src/GlassCorners.h"
#include <QCache>
#include <QColor>
#include <QPainter>
#include <QPainterPath>
#include <QRectF>
#include <QtMath>

// One look for every taskbar popup: start menu, quick settings, calendar and
// AI station. Python twin: apps/kylin-lqui-settings/popup_style.py (keep the
// two in sync). There are no per-popup skins; the global effects tier
// (shared/effects) decides glass vs. the flat fallback and the motion scale.
namespace PopupStyle {
constexpr qreal Radius=24.;          // outer corner radius of every popup
constexpr int Gap=8;                 // distance to the taskbar / anchor
// Motion: an in-place fade. Moving or reshaping X11 windows per frame stalls
// the compositor on the FTG340, so no popup slides or rises.
constexpr int OpenMs=150,CloseMs=120;
// Thin light edge drawn over the glass (and over the flat fallback).
inline QColor edgeColor(bool light=false){return light?QColor(255,255,255,195):QColor(255,255,255,92);}
constexpr qreal EdgeWidth=1.;
// Lite / off tier, or no capture available: same shape, flat body.
inline QColor fallbackFill(bool light=false){return light?QColor(242,247,252,242):QColor(23,33,44,242);}
// Text on the popup surface.
inline QColor text(bool light=false){return QColor(light?QStringLiteral("#142230"):QStringLiteral("#eef3fa"));}
inline QColor muted(bool light=false){return QColor(light?QStringLiteral("#3c5064"):QStringLiteral("#b9c9d8"));}
inline QColor accent(bool light=false){return QColor(light?QStringLiteral("#0f766e"):QStringLiteral("#a0e7ce"));}

inline QPainterPath shape(const QRectF &rect,qreal radius=Radius){
    return GlassCorners::path(rect, radius);
}

// Paint events (including fades) only composite one cached layer. A rim and
// its flat counterpart share geometry, with a separate entry per device scale.
inline void paintLayer(QPainter &p, const QRectF &rect, qreal radius, bool flat, bool light=false){
    if (rect.isEmpty()) return;
    const qreal dpr = p.device()->devicePixelRatioF();
    const QString key = QStringLiteral("%1/%2/%3/%4/%5/%6").arg(rect.width(),0,'g',16)
        .arg(rect.height(),0,'g',16).arg(radius,0,'g',16).arg(dpr,0,'g',16).arg(flat).arg(light);
    static thread_local QCache<QString,QImage> cache(8);
    QImage *image = cache.object(key);
    if (!image) {
        image = new QImage(QSize(qCeil(rect.width()*dpr), qCeil(rect.height()*dpr)), QImage::Format_ARGB32_Premultiplied);
        image->setDevicePixelRatio(dpr);
        image->fill(Qt::transparent);
        QPainter layer(image);
        layer.setRenderHint(QPainter::Antialiasing);
        const QRectF local(QPointF(), rect.size());
        if (flat) layer.fillPath(shape(local, radius), fallbackFill(light));
        if (light) {
            const qreal outerInset = EdgeWidth/2;
            layer.setPen(QPen(QColor(20,38,58,34), EdgeWidth, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
            layer.setBrush(Qt::NoBrush);
            layer.drawPath(shape(local.adjusted(outerInset,outerInset,-outerInset,-outerInset), qMax<qreal>(0.,radius-outerInset)));
            QLinearGradient rim(local.topLeft(), local.bottomRight());
            rim.setColorAt(0., QColor(255,255,255,210));
            rim.setColorAt(.5, QColor(255,255,255,75));
            rim.setColorAt(1., QColor(255,255,255,130));
            const qreal innerInset = EdgeWidth*1.5;
            layer.setPen(QPen(QBrush(rim), EdgeWidth, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
            layer.drawPath(shape(local.adjusted(innerInset,innerInset,-innerInset,-innerInset), qMax<qreal>(0.,radius-innerInset)));
        } else {
            QLinearGradient rim(local.topLeft(), local.bottomRight());
            rim.setColorAt(0., edgeColor(false));
            rim.setColorAt(.45, QColor(232,244,255,28));
            rim.setColorAt(1., QColor(220,238,255,54));
            const qreal inset = EdgeWidth/2;
            layer.setPen(QPen(QBrush(rim), EdgeWidth, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
            layer.setBrush(Qt::NoBrush);
            layer.drawPath(shape(local.adjusted(inset,inset,-inset,-inset), radius-inset));
        }
        layer.end();
        cache.insert(key, image);
    }
    p.drawImage(rect.topLeft(), *image);
}
inline void paintEdge(QPainter &p,const QRectF &rect,qreal radius=Radius,bool light=false){
    p.save();
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    paintLayer(p, rect, radius, false, light);
    p.restore();
}
inline void paintFallback(QPainter &p,const QRectF &rect,qreal radius=Radius,bool light=false){
    paintLayer(p, rect, radius, true, light);
}

// Brightness the GPU popup glass gives a backdrop of a given brightness,
// measured on the FTG340 (dark desktop 8->4, mid grey 128->64, white 250->81).
inline qreal glassBrightness(qreal lum){
    static const qreal xs[]={0,8,128,250,255},ys[]={2,4,64,81,82};
    for(int i=0;i<4;++i)if(lum<=xs[i+1])return ys[i]+(ys[i+1]-ys[i])*(lum-xs[i])/qMax<qreal>(xs[i+1]-xs[i],1);
    return ys[4];
}
// Instant glass-like surface from the captured backdrop (CPU blur + the
// curve above, ~15 ms): shown while the real glass renders, so opening has
// the right brightness from the first frame and the glass fades in calmly.
inline QImage standIn(const QImage &capture,const QSize &physical,qreal dpr,qreal radius=Radius,bool light=false){
    if(capture.isNull()||physical.isEmpty())return {};
    QImage small=capture.scaled(qMax(1,physical.width()/12),qMax(1,physical.height()/12),Qt::IgnoreAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
    for(int y=0;y<small.height();++y){
        auto *line=reinterpret_cast<QRgb*>(small.scanLine(y));
        for(int x=0;x<small.width();++x){
            const QRgb c=line[x];const qreal lum=.2126*qRed(c)+.7152*qGreen(c)+.0722*qBlue(c);
            if (light) {
                const qreal veil=qBound<qreal>(0.55, 0.85 - (lum/255.0)*0.32, 0.85);
                line[x]=qRgb(qBound(0,qRound(qRed(c)*(1-veil)+246*veil),255),
                             qBound(0,qRound(qGreen(c)*(1-veil)+250*veil),255),
                             qBound(0,qRound(qBlue(c)*(1-veil)+255*veil),255));
            } else {
                const qreal scale=glassBrightness(lum)/qMax<qreal>(lum,1);
                line[x]=qRgb(qMin(255,qRound(qRed(c)*scale)),qMin(255,qRound(qGreen(c)*scale)),qMin(255,qRound(qBlue(c)*scale)));
            }
        }
    }
    const QImage blurred=small.scaled(physical,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
    QImage out(physical,QImage::Format_ARGB32_Premultiplied);out.fill(Qt::transparent);
    {QPainter p(&out);p.setRenderHint(QPainter::Antialiasing);p.setClipPath(shape(QRectF(QPointF(),QSizeF(physical)),radius*dpr));p.drawImage(0,0,blurred);}
    out.setDevicePixelRatio(dpr);return out;
}
// 8x8 brightness fingerprint of a backdrop; two captures with close
// fingerprints can share one rendered glass.
inline QByteArray backdropSignature(const QImage &capture){
    if(capture.isNull())return {};
    const QImage small=capture.scaled(8,8,Qt::IgnoreAspectRatio,Qt::SmoothTransformation).convertToFormat(QImage::Format_Grayscale8);
    QByteArray out;for(int y=0;y<8;++y)out.append(reinterpret_cast<const char*>(small.constScanLine(y)),8);return out;
}
inline bool signatureClose(const QByteArray &a,const QByteArray &b,int limit=14){
    if(a.size()!=64||b.size()!=64)return false;
    int sum=0;for(int i=0;i<64;++i)sum+=qAbs(int(uchar(a[i]))-int(uchar(b[i])));
    return sum/64<=limit;
}
}
