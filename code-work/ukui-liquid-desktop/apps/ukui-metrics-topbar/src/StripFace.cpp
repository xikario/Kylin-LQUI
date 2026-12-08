#include "StripFace.h"
#include "CohesiveGlass.h"
#include "../../ukui-fences/src/Palette.h"
#include "../../../shared/effects/EffectsPolicy.h"
#include <QStandardPaths>
#include <QPainterPath>
#include <QFontMetricsF>
#include <QFontDatabase>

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
bool semanticInk(const QColor &ink){
    const int hue=ink.hsvHue();
    return qGray(ink.rgb())>=175 && (ink.hsvSaturation()<38 || (hue>=175 && hue<=255));
}
const QColor amber("#f6c177"),coral("#f28b82");
QColor valueInk(const QColor &ink,int channel,double value){
    if(!semanticInk(ink))return ink;
    if(channel==ResourceHub::Cpu){
        if(value>=95)return coral;
        if(value>=85)return amber;
    }else if(channel==ResourceHub::Thermal){
        if(value>=88)return coral;
        if(value>=75)return amber;
    }
    return ink;
}
QColor labelInk(QColor ink){ink.setAlpha(165);return ink;}

// Cover the brightest possible text background with just enough smoke for
// labels and either alert state. Sample the material once, before adding its rim.
int readingVeil(const QImage &glass,const StripOptions &options){
    int red=0,green=0,blue=0;
    for(int y=glass.height()/5;y<glass.height()*4/5;++y){
        const QRgb *row=reinterpret_cast<const QRgb *>(glass.constScanLine(y));
        for(int x=0;x<glass.width();++x){
            red=qMax(red,qRed(row[x]));green=qMax(green,qGreen(row[x]));blue=qMax(blue,qBlue(row[x]));
        }
    }
    const QColor peak(red,green,blue);
    const bool alerts=semanticInk(options.textColor) && (options.channels&(ResourceHub::Cpu|ResourceHub::Thermal));
    int low=58,high=255;
    while(low<high){
        const int alpha=(low+high)/2;
        const QColor bg=Palette::mix(peak,Qt::black,alpha/255.);
        const QColor label=Palette::mix(bg,options.textColor,labelInk(options.textColor).alphaF());
        if(Palette::contrast(label,bg)>=7.1 && (!alerts || Palette::contrast(coral,bg)>=7.1))
            high=alpha;
        else low=alpha+1;
    }
    return high;
}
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
    const bool optical=!bg.isNull() && LquiEffects::glassMaterial();
    if(optical && options.material==StripOptions::FollowDock){
        QSettings dock(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)+"/ukui/liquid-panel.ini",QSettings::IniFormat);
        const auto finish=dock.value("appearance/materialStyle","liquid").toString();
        optics.setFinish(finish=="frosted"?LiquidOpticsRenderer::Finish::Frosted:finish=="soft"?LiquidOpticsRenderer::Finish::Soft:LiquidOpticsRenderer::Finish::Liquid);
        optics.setOptics(dock.value("appearance/refraction",CohesiveGlass::Refraction).toDouble(),.15,
                         dock.value("appearance/highlight",CohesiveGlass::Highlight).toDouble(),dock.value("appearance/chroma",CohesiveGlass::Chroma).toDouble());
        optics.setMaterial(dock.value("appearance/clarity",CohesiveGlass::Clarity).toDouble(),dock.value("appearance/liquidStrength",CohesiveGlass::Strength).toDouble());
    }else if(optical){
        const bool liquid=options.material==StripOptions::Liquid;
        optics.setFinish(liquid?LiquidOpticsRenderer::Finish::Original:LiquidOpticsRenderer::Finish::Frosted);
        optics.setOptics(liquid?5.0:0.0,.23,.70,1.05);
        optics.setMaterial(liquid?.58:.05,liquid?1.55:0.0);
    }
    // PNG transport preserves pixels but loses the Qt device pixel ratio.
    // Include a margin of the actual wallpaper for sampling the curved edge.
    const QRectF bounds{QPointF(),QSizeF(logical)};
    const auto shape=GlassCorners::path(bounds,logical.height()/2.);
    glass={};
    if(optical){
        QImage backdrop=bg;backdrop.setDevicePixelRatio(dpr);
        optics.setWallpaper(backdrop);optics.setAdaptiveSmoke(false);
        optics.setCornerExponent(3.0);optics.setGrain(true);
        glass=optics.renderPanel(QRect(QPoint(8,8),logical),logical.height()/2.)
            .convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }
    const bool darkInk=qGray(options.textColor.rgb())<130;
    const bool flat=glass.isNull();
    if(flat){
        glass=QImage(logical*dpr,QImage::Format_ARGB32_Premultiplied);
        glass.setDevicePixelRatio(dpr);glass.fill(Qt::transparent);
    }
    const int veil=flat?255:darkInk?120:readingVeil(glass,options);
    QPainter finish(&glass);finish.setRenderHint(QPainter::Antialiasing);
    if(!flat)finish.setCompositionMode(QPainter::CompositionMode_SourceAtop);
    finish.fillPath(shape,darkInk?QColor(245,248,250,veil):flat?QColor(17,24,30):QColor(0,0,0,veil));
    if(!LquiEffects::glassMaterial())return;
    QLinearGradient rim(bounds.topLeft(),bounds.bottomRight());
    rim.setColorAt(0,QColor(247,251,255,165));rim.setColorAt(.45,QColor(223,237,248,35));rim.setColorAt(1,QColor(210,232,245,90));
    finish.setCompositionMode(QPainter::CompositionMode_SourceAtop);
    finish.setPen(QPen(rim,1.6));finish.setBrush(Qt::NoBrush);finish.drawPath(shape);
}
void StripFace::paint(QPainter &p,const StripOptions &o,const QJsonObject &sample) const{
    p.save();p.setRenderHint(QPainter::Antialiasing);
    const QSize sz=size(o);
    p.drawImage(QPointF(),glass);
    p.scale(o.scale/100.,o.scale/100.);
    QFont label=p.font();if(!o.fontFamily.isEmpty())label.setFamily(o.fontFamily);label.setPixelSize(12);label.setWeight(QFont::Medium);
    QFont number=QFontDatabase::systemFont(QFontDatabase::FixedFont);
    number.setStyleHint(QFont::TypeWriter);number.setPixelSize(13);number.setWeight(QFont::DemiBold);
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
        p.setFont(label);p.setPen(labelInk(o.textColor));p.drawText(QPointF(x+4,baseline),f.label);
        p.setFont(number);p.setPen(valueInk(o.textColor,f.bit,val));
        p.drawText(QPointF(x+f.width-4-valueMetrics.horizontalAdvance(value),baseline),value);
        x+=f.width;
    }
    p.restore();
}
