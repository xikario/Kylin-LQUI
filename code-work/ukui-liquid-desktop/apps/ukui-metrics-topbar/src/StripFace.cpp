#include "StripFace.h"
#include "CohesiveGlass.h"
#include "../../../shared/effects/EffectsPolicy.h"
#include <QStandardPaths>
#include <QPainterPath>
#include <QFontMetricsF>

QString StripOptions::configPath(){
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)+"/kylin-lqui/resource-bar.ini";
}
StripOptions StripOptions::load(){
    StripOptions o;QSettings s(configPath(),QSettings::IniFormat);
    o.enabled=s.value("enabled",false).toBool();o.hideMaximized=s.value("hideMaximized",true).toBool();
    o.material=Material(qBound(0,s.value("material",int(Liquid)).toInt(),int(FollowDock)));
    o.fontFamily=s.value("fontFamily").toString();
    const QColor color(s.value("textColor",o.textColor.name()).toString());
    if(color.isValid())o.textColor=color;
    o.channels=s.value("channels",o.channels).toInt()&31;
    if(!o.channels)o.channels=ResourceHub::Cpu;
    o.scale=qBound(80,s.value("scale",100).toInt(),140);
    o.align=qBound(0,s.value("align",1).toInt(),2);o.screen=s.value("screen").toString();return o;
}
bool StripOptions::save() const{
    QSettings s(configPath(),QSettings::IniFormat);s.setValue("enabled",enabled);s.setValue("hideMaximized",hideMaximized);
    s.setValue("material",int(material));
    s.setValue("fontFamily",fontFamily);s.setValue("textColor",textColor.name());
    s.setValue("channels",channels);s.setValue("scale",scale);s.setValue("align",align);s.setValue("screen",screen);s.sync();return s.status()==QSettings::NoError;
}
namespace {
struct Segment{QString label,unit;int bit,width;const char *key;};
const Segment fields[]={{"CPU","%",ResourceHub::Cpu,76,"cpu"},{"GPU","%",ResourceHub::Gpu,76,"gpu"},
    {"内存"," GiB",ResourceHub::Memory,98,"memoryGiB"},{"温度","°",ResourceHub::Thermal,74,"temperature"},
    {"↓","",ResourceHub::Network,85,"down"},{"↑","",ResourceHub::Network,85,"up"}};
}
QSize StripFace::size(const StripOptions &o){
    int w=16;for(const auto &f:fields)if(o.channels&f.bit)w+=f.width;
    return {qRound(w*o.scale/100.),qRound(33*o.scale/100.)};
}
QRect StripFace::placement(const StripOptions &o, const QRect &screen){
    const auto sz=size(o);
    const int x=o.align==0 ? screen.left()+12 : o.align==2 ? screen.right()-sz.width()-11 : screen.center().x()-sz.width()/2;
    return {QPoint(qBound(screen.left(),x,qMax(screen.left(),screen.right()-sz.width()+1)),screen.top()+8),sz};
}
QJsonObject StripFace::example(){return {{"cpu",24},{"gpu",12},{"memoryGiB",8.6},{"temperature",46},{"down",2.4*1048576},{"up",68*1024}};}
void StripFace::prepare(const QImage &bg,const QSize &logical,qreal dpr,const StripOptions &options){
    glass={};
    if(bg.isNull() || !LquiEffects::glassMaterial())return;
    if(options.material==StripOptions::FollowDock){
        QSettings dock(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)+"/ukui/liquid-panel.ini",QSettings::IniFormat);
        const auto finish=dock.value("appearance/materialStyle","liquid").toString();
        optics.setFinish(finish=="frosted"?LiquidOpticsRenderer::Finish::Frosted:finish=="soft"?LiquidOpticsRenderer::Finish::Soft:LiquidOpticsRenderer::Finish::Liquid);
        optics.setOptics(dock.value("appearance/refraction",CohesiveGlass::Refraction).toDouble(),.15,
                         dock.value("appearance/highlight",CohesiveGlass::Highlight).toDouble(),dock.value("appearance/chroma",CohesiveGlass::Chroma).toDouble());
        optics.setMaterial(dock.value("appearance/clarity",CohesiveGlass::Clarity).toDouble(),dock.value("appearance/liquidStrength",CohesiveGlass::Strength).toDouble());
    }else{
        const bool liquid=options.material==StripOptions::Liquid;
        optics.setFinish(liquid?LiquidOpticsRenderer::Finish::Original:LiquidOpticsRenderer::Finish::Frosted);
        optics.setOptics(liquid?5.0:0.0,.23,.70,1.05);
        optics.setMaterial(liquid?.58:.05,liquid?1.55:0.0);
    }
    // PNG transport preserves pixels but loses the Qt device pixel ratio.
    // Include a margin of the actual wallpaper for sampling the curved edge.
    QImage backdrop=bg;backdrop.setDevicePixelRatio(dpr);
    optics.setWallpaper(backdrop);optics.setAdaptiveSmoke(false);
    glass=optics.renderPanel(QRect(QPoint(8,8),logical),logical.height()/2.);
}
void StripFace::paint(QPainter &p,const StripOptions &o,const QJsonObject &sample) const{
    p.save();p.setRenderHint(QPainter::Antialiasing);
    const QSize sz=size(o);QRectF r=QRectF(QPointF(),QSizeF(sz)).adjusted(.7,.7,-.7,-.7);
    QPainterPath shape;shape.addRoundedRect(r,r.height()/2,r.height()/2);p.setClipPath(shape);
    if(!glass.isNull())p.drawImage(r,glass,glass.rect());
    const bool darkInk=qGray(o.textColor.rgb())<130;
    const int veil=glass.isNull()?198:darkInk?85:58;
    p.fillPath(shape,darkInk?QColor(245,248,250,veil):QColor(12,19,25,veil));
    QLinearGradient rim(r.topLeft(),r.bottomLeft());rim.setColorAt(0,QColor(255,255,255,168));rim.setColorAt(.48,QColor(223,237,248,35));rim.setColorAt(1,QColor(210,232,245,90));
    p.setBrush(Qt::NoBrush);p.setPen(QPen(QBrush(rim),1));p.drawPath(shape);
    p.scale(o.scale/100.,o.scale/100.);
    QFont label=p.font();if(!o.fontFamily.isEmpty())label.setFamily(o.fontFamily);label.setPixelSize(12);label.setWeight(QFont::Medium);
    QFont number=label;number.setPixelSize(13);number.setWeight(QFont::DemiBold);
    const QFontMetricsF labelMetrics(label,p.device()),valueMetrics(number,p.device());
    const auto labelRef=labelMetrics.tightBoundingRect(QStringLiteral("CPU内存温度"));
    const auto valueRef=valueMetrics.tightBoundingRect(QStringLiteral("08%GiB"));
    const qreal center=sz.height()/(2.*o.scale/100.);
    const qreal nominal=center-(qMin(labelRef.top(),valueRef.top())+qMax(labelRef.bottom(),valueRef.bottom()))/2.;
    const auto transform=p.deviceTransform();
    const qreal baseline=(qRound(transform.map(QPointF(0,nominal)).y())-transform.dy())/transform.m22();
    qreal x=8;
    for(const auto &f:fields){
        if(!(o.channels&f.bit))continue;
        const double val=sample.value(f.key).toDouble(-1);
        QString value=QStringLiteral("—");
        if(val>=0){
            if(f.bit==ResourceHub::Network){
                value=StationMetrics::rate(val);value.remove(QLatin1Char(' '));
            }else value=(f.bit==ResourceHub::Memory?QString::number(val,'f',1):QString::number(qRound(val)))+f.unit;
        }
        if(x>8 && f.key!=QStringLiteral("up")){p.setPen(QColor(215,232,242,45));p.drawLine(QPointF(x,11),QPointF(x,22));}
        const qreal labelWidth=labelMetrics.horizontalAdvance(f.label);
        value=valueMetrics.elidedText(value,Qt::ElideRight,f.width-labelWidth-12);
        const qreal pairWidth=labelWidth+5+valueMetrics.horizontalAdvance(value);
        const qreal left=x+(f.width-pairWidth)/2;
        QColor secondary=o.textColor;secondary.setAlpha(205);
        p.setFont(label);p.setPen(secondary);p.drawText(QPointF(left,baseline),f.label);
        p.setFont(number);p.setPen(o.textColor);p.drawText(QPointF(left+labelWidth+5,baseline),value);
        x+=f.width;
    }
    p.restore();
}
