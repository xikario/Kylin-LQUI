#include "../src/StripFace.h"
#include "StripTextProbe.h"
#include "../../ukui-fences/src/Palette.h"
#include <QApplication>
#include <QDebug>
#include <QTemporaryDir>

int main(int argc,char **argv){
    QTemporaryDir config;
    qputenv("XDG_CONFIG_HOME",config.path().toUtf8());
    QApplication app(argc,argv);
    StripOptions o;
    o.channels=ResourceHub::Cpu;
    StripFace face;
    bool ok=true;
    auto check=[&](bool pass,const char *message){if(!pass){ok=false;qCritical()<<message;}};
    auto inspect=[&](int channel,const char *key,double value){
        o.channels=channel;
        StripTextProbe probe;
        QPainter p(&probe);
        face.paint(p,o,{{key,value}});
        return probe.engine.runs;
    };
    const QColor normal=o.textColor, amber("#f6c177"), coral("#f28b82");
    auto expect=[&](int channel,const char *key,double value,const QColor &ink){
        const auto runs=inspect(channel,key,value);
        check(runs.size()>=2 && runs.last().ink==ink,"incorrect value threshold or ink");
        check(!runs.isEmpty() && runs.first().ink.alpha()==165,"secondary label alpha");
    };
    expect(ResourceHub::Cpu,"cpu",84.9,normal);expect(ResourceHub::Cpu,"cpu",85,amber);
    expect(ResourceHub::Cpu,"cpu",94.9,amber);expect(ResourceHub::Cpu,"cpu",95,coral);
    expect(ResourceHub::Thermal,"temperature",74.9,normal);expect(ResourceHub::Thermal,"temperature",75,amber);
    expect(ResourceHub::Thermal,"temperature",87.9,amber);expect(ResourceHub::Thermal,"temperature",88,coral);
    expect(ResourceHub::Gpu,"gpu",99,normal);expect(ResourceHub::Cpu,"cpu",-1,normal);
    const auto ones=inspect(ResourceHub::Cpu,"cpu",11),eights=inspect(ResourceHub::Cpu,"cpu",88);
    const auto hundred=inspect(ResourceHub::Cpu,"cpu",100);
    if(ones.size()<2 || eights.size()<2 || hundred.size()<2)return 1;
    const QFontMetricsF fm(ones.last().font);
    for(QChar digit:QStringLiteral("123456789"))
        check(qAbs(fm.horizontalAdvance(digit)-fm.horizontalAdvance('0'))<.02,"numeric glyphs must be tabular");
    check(ones.first().origin==hundred.first().origin && ones.last().origin==eights.last().origin,
          "stable label and equal-length value positions");
    check(qAbs(ones.last().origin.x()+fm.horizontalAdvance(ones.last().text)-
                hundred.last().origin.x()-fm.horizontalAdvance(hundred.last().text))<.1,
          "changing digit count preserves the value right edge");
    for(QColor custom:{QColor("#25313b"),QColor("#ffcf70")}){
        o.textColor=custom;expect(ResourceHub::Cpu,"cpu",100,custom);
    }

    o.textColor=normal;o.channels=ResourceHub::Cpu;
    const QSize size=StripFace::size(o);
    for(qreal dpr:{1.,1.5,2.}){
        QImage bg((size+QSize(16,16))*dpr,QImage::Format_RGB32);bg.fill(Qt::white);
        face.prepare(bg,size,dpr,o);
        QImage rendered(size*dpr,QImage::Format_ARGB32_Premultiplied);
        rendered.setDevicePixelRatio(dpr);rendered.fill(Qt::transparent);
        {QPainter p(&rendered);face.paint(p,o,{{"cpu",95}});}
        const auto body=rendered.pixelColor(qRound(45*dpr),qRound(8*dpr));
        check(body.alpha()==255 && rendered.pixelColor(0,0).alpha()==0,"capsule coverage at native DPR");
        check(Palette::contrast(coral,body)>=7 && Palette::contrast(Palette::mix(body,normal,165/255.),body)>=7,
              "alert and secondary ink retain 7:1 against a white wallpaper");
    }
    if(ok)qInfo()<<"PASS thresholds, custom ink, tabular positions, squircle coverage and 7:1 contrast";
    return ok?0:1;
}
