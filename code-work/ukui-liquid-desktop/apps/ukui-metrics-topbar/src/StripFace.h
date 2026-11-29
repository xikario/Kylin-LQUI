#pragma once
#include "ResourceHub.h"
#include "LiquidOpticsRenderer.h"
#include <QImage>
#include <QJsonObject>
#include <QPainter>
#include <QSettings>
struct StripOptions {
    bool enabled=false, hideMaximized=true;
    int channels=ResourceHub::Cpu|ResourceHub::Memory|ResourceHub::Thermal|ResourceHub::Network;
    int scale=100,align=1;
    enum Material { Liquid, Frosted, FollowDock };
    Material material=Liquid;
    QString screen, fontFamily;
    QColor textColor=QColor("#f5f8fa");
    static QString configPath();
    static StripOptions load();
    bool save() const;
};
class StripFace {
public:
    static QSize size(const StripOptions &);
    static QRect placement(const StripOptions &, const QRect &screen);
    static QJsonObject example();
    static QRect backdropRect(const QRect &bar){return bar.adjusted(-8,-8,8,8);}
    void prepare(const QImage &background,const QSize &logical,qreal dpr,const StripOptions &options);
    void paint(QPainter &,const StripOptions &,const QJsonObject &) const;
private:
    QImage glass;
    LiquidOpticsRenderer optics;
};
