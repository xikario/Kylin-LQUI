#include <QApplication>
#include <QToolButton>
#include <QStyleOptionToolButton>
#include <QPainter>
#include <QDebug>
#include <QDir>
#include <cstdlib>

class UKUITaskGroup : public QWidget {
    Q_OBJECT
};
static void check(bool ok,const char *message){if(!ok){qCritical()<<message;std::exit(1);}}
int main(int argc,char **argv) {
    QApplication app(argc,argv);
    UKUITaskGroup group;QToolButton button(&group);button.resize(44,48);button.setProperty("liquidDockIconSize",32);
    QPixmap source(96,96);source.fill(Qt::transparent);
    {QPainter p(&source);p.setRenderHint(QPainter::Antialiasing);p.setPen(Qt::NoPen);p.setBrush(QColor("#49c886"));p.drawRoundedRect(QRectF(8,8,80,80),16,16);}
    QIcon icon(source);
    // Icon themes may supply visually different artwork at different sizes.
    QPixmap small(32,32);small.fill(Qt::red);icon.addPixmap(small);
    QStyleOptionToolButton option;option.initFrom(&button);option.rect=button.rect();option.icon=icon;
    option.iconSize=QSize(32,32);option.toolButtonStyle=Qt::ToolButtonIconOnly;option.state=QStyle::State_Enabled;
    auto render=[&](qreal scale){
        button.setProperty("liquidDockScale",scale);button.setProperty("liquidDockLift",6.4*(scale-1));
        const qreal dpr=button.devicePixelRatioF();QImage image(QSize(qRound(44*dpr),qRound(48*dpr)),QImage::Format_ARGB32_Premultiplied);
        image.setDevicePixelRatio(dpr);image.fill(Qt::transparent);
        QPainter p(&image);app.style()->drawControl(QStyle::CE_ToolButtonLabel,&option,&p,&button);
        check(!p.testRenderHint(QPainter::SmoothPixmapTransform),"Dock painting restores caller painter state");
        return image;
    };
    const QImage start=render(1.),a=render(1.010),b=render(1.012),end=render(1.2);
    check(a!=b,"fractional scale increments change pixels instead of integer-size stair steps");
    const QColor rest=start.pixelColor(start.width()/2,start.height()/2),hover=end.pixelColor(end.width()/2,end.height()/2);
    check(rest==hover&&rest.green()>rest.red(),"one icon raster variant is retained throughout magnification");
    option.state|=QStyle::State_MouseOver;
    check(render(1.2)==end,"native MouseOver does not replace the raster during the animation");
    auto plate=[&](QStyle::State state){option.state=state;QImage image(44,48,QImage::Format_ARGB32_Premultiplied);image.fill(Qt::transparent);button.setProperty("liquidDockScale",1.);button.setProperty("liquidDockLift",0.);QPainter p(&image);app.style()->drawComplexControl(QStyle::CC_ToolButton,&option,&p,&button);return image;};
    check(plate(QStyle::State_Enabled)==plate(QStyle::State_Enabled|QStyle::State_MouseOver),"hover does not add a native task-button background plate");
    check(render(.90)!=render(1.),"pressed scale can shrink the clicked icon");
    // A window asking for attention (new chat message) sets the OEM "urgent"
    // property. The native plate is omitted for the Dock, so an amber marker
    // must be drawn instead, also when the urgent window is inside a group.
    auto amber=[](const QImage &image){int n=0;for(int y=0;y<image.height();++y)for(int x=0;x<image.width();++x){const QColor c=image.pixelColor(x,y);if(c.alpha()>40&&c.red()>180&&c.green()>110&&c.blue()<90&&c.red()>c.blue()+100)++n;}return n;};
    const QImage calm=plate(QStyle::State_Enabled);
    check(amber(calm)==0,"no attention marker without an urgent window");
    button.setProperty("urgent",true);
    const QImage urgent=plate(QStyle::State_Enabled);
    check(amber(urgent)>20,"urgent task button shows an amber attention marker");
    // All changed pixels must fit on the upper-right corner of the 32px icon.
    const QRect badgeBounds(30,6,12,12);
    for(int y=0;y<calm.height();++y)for(int x=0;x<calm.width();++x)
        if(calm.pixel(x,y)!=urgent.pixel(x,y))check(badgeBounds.contains(x,y),"badge never tints or outlines the button");
    button.setProperty("urgent",false);
    QToolButton member(&group);member.hide();member.setProperty("urgent",true);
    check(amber(plate(QStyle::State_Enabled))>20,"group with an urgent window shows the marker");
    member.setProperty("urgent",false);
    check(amber(plate(QStyle::State_Enabled))==0,"marker clears once the window is attended");
    button.setProperty("liquidDockTrayAttention",true);
    check(amber(plate(QStyle::State_Enabled))>20,"blank WeChat tray frame lights the Dock without window urgency");
    member.setProperty("urgent",true);
    button.setProperty("liquidDockTrayAttention",false);
    check(plate(QStyle::State_Enabled)==calm,"expired message pulse clears even when a window still demands attention");
    urgent.save("artifacts/dock-paint/urgent.png");
    QDir().mkpath("artifacts/dock-paint");start.save("artifacts/dock-paint/rest.png");end.save("artifacts/dock-paint/hover.png");
    qInfo()<<"PASS Dock fractional painting and stable icon raster at DPR"<<button.devicePixelRatioF();
}

#include "dock_paint_test.moc"
