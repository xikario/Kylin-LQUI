#pragma once
// Inspect the Qt text operations themselves; changing glyphs (including
// descenders in GiB and rates) must not move any segment's baseline.
#include <QPaintEngine>
#include <QPainter>
#include <QVector>
class StripTextProbe final : public QPaintDevice {
public:
    class Engine final:public QPaintEngine{
    public:
        Engine():QPaintEngine(QPaintEngine::AllFeatures){}
        bool begin(QPaintDevice*) override {return true;}
        bool end() override {return true;}
        Type type() const override{return User;}
        void updateState(const QPaintEngineState &) override{}
        void drawPixmap(const QRectF &,const QPixmap &,const QRectF &) override{}
        void drawPath(const QPainterPath &) override{}
        void drawPolygon(const QPointF *,int,PolygonDrawMode) override{}
        void drawPolygon(const QPoint *,int,PolygonDrawMode) override{}
        struct Run {QString text; QPointF origin; QFont font; QColor ink;};
        QVector<Run> runs;
        void drawTextItem(const QPointF &p,const QTextItem &item) override{
            baselines.append(p.y());
            runs.append({item.text(),p,item.font(),state->pen().color()});
        }
        QVector<qreal> baselines;
    };
    mutable Engine engine;
    QPaintEngine *paintEngine() const override{return &engine;}
    int metric(PaintDeviceMetric m) const override{
        if(m==PdmWidth || m==PdmHeight)return 1024;
        if(m==PdmDepth)return 32;
        if(m==PdmDevicePixelRatio)return 1;
        if(m==PdmDevicePixelRatioScaled)return int(devicePixelRatioFScale());
        return 96;
    }
};
