#include "FencesSettingsWindow.h"
#pragma once
#include "DesktopIcon.h"
#include "FileClipboard.h"
#include <QComboBox>
#include <QDialog>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QSlider>

static void checkIconLabelOnWhite()
{
    DesktopItem item;
    item.displayName = QStringLiteral("桌面 H");
    DesktopIcon icon(item);
    icon.setFontSize(14);
    const qreal dpr = icon.devicePixelRatioF();
    const auto renderLabel = [&] {
        QImage image(icon.size() * dpr, QImage::Format_RGB32);
        image.setDevicePixelRatio(dpr);
        image.fill(Qt::white);
        icon.render(&image, QPoint(), QRegion(), QWidget::DrawChildren);
        const int top = qCeil(icon.contentIconRect().bottom() * dpr);
        return image.copy(0, top, image.width(), image.height() - top);
    };
    icon.setFontColor(Qt::black);
    const auto ink = renderLabel(); // The dark label's white shadow blends into the background.
    icon.setFontColor(Qt::white);
    const auto light = renderLabel();
    icon.setCut(true);
    const auto cut = renderLabel();

    int firstInk = ink.height(), firstHalo = light.height(), contactPixels = 0, brightStrokes = 0;
    int darkestCut = 255;
    for (int y = 0; y < ink.height(); ++y) {
        for (int x = 0; x < ink.width(); ++x) {
            const int glyph = qGray(ink.pixel(x, y));
            const int label = qGray(light.pixel(x, y));
            if (glyph < 235) firstInk = qMin(firstInk, y);
            if (label < 245) firstHalo = qMin(firstHalo, y);
            if (glyph > 230 && label < 115) ++contactPixels;
            if (glyph < 25 && label > 230) ++brightStrokes;
            darkestCut = qMin(darkestCut, qGray(cut.pixel(x, y)));
        }
    }
    check(firstHalo < firstInk && contactPixels > 3 && brightStrokes > 3,
          "white icon label on white has an upper halo, dark contact shadow and bright strokes");
    check(darkestCut > 150 && darkestCut < 235, "cut label on white stays visible and subdued");
}

static void checkMatchingIconHover(const DesktopItem &item)
{
    QWidget surface;
    auto palette=surface.palette();palette.setColor(QPalette::Window,QColor("#334a62"));
    surface.setPalette(palette);surface.setAutoFillBackground(true);surface.resize(520,260);
    DesktopItem textured=item;QPixmap artwork(64,64);artwork.fill(QColor("#20c070"));
    {QPainter pattern(&artwork);pattern.setPen(QPen(QColor("#2040b0"),4));
     for(int n=8;n<64;n+=12){pattern.drawLine(n,4,n,60);pattern.drawLine(4,n,60,n);}}
    textured.icon=QIcon(artwork);
    DesktopIcon desktop(textured,&surface),fence(textured,&surface);
    desktop.move(70,35);fence.move(290,35);
    surface.show();desktop.show();fence.show();settle(40);
    const auto sendState=[](DesktopIcon &icon,QEvent::Type type){QEvent event(type);QApplication::sendEvent(&icon,&event);};
    for(auto fenceStyle:{IconVisualStyle::Native,IconVisualStyle::LiquidPlate})for(qreal scale:{.75,1.,1.75}) {
        desktop.setVisualScale(scale);fence.setVisualScale(scale);
        desktop.setIconAppearance(IconVisualStyle::LiquidPlate,IconSurface::Desktop,QColor("#7199df"),.62);
        fence.setIconAppearance(fenceStyle,IconSurface::Fence,QColor("#7199df"),.40);
        desktop.setSelected(false);fence.setSelected(false);
        sendState(desktop,QEvent::Leave);sendState(fence,QEvent::Leave);
        const QImage desktopIdle=desktop.grab().toImage(),fenceIdle=fence.grab().toImage();
        sendState(desktop,QEvent::Enter);sendState(fence,QEvent::Enter);
        const QImage desktopHover=desktop.grab().toImage(),fenceHover=fence.grab().toImage();
        const qreal d=desktop.devicePixelRatioF();
        // Compare the artwork/upper frame only: native and plated styles retain
        // their existing caption spacing. Neither may use the entire grid cell.
        const int height=qFloor(qMin(desktop.contentIconRect().bottom(),fence.contentIconRect().bottom())*d);
        const QRect top(0,0,desktopHover.width(),height);
        check(desktopHover.copy(top)==fenceHover.copy(top),
              "fence hover matches the desktop outline for native and plated artwork at every icon scale");
        int changes=0,outside=0;
        for(int y=0;y<height;++y)for(int x=0;x<fenceHover.width();++x)
            if(fenceHover.pixel(x,y)!=fenceIdle.pixel(x,y)) {
                ++changes;
                if(!fence.plateRect().adjusted(-1.5,-1.5,1.5,1.5).contains(QPointF(x/d,y/d)))++outside;
            }
        check(changes>0&&outside==0,"hover has visible feedback confined to the icon rather than the full cell");
        // The rounded artwork has transparent corners; the hover fill is
        // expected to show through those. Check its opaque patterned centre.
        const qreal inset=fence.contentIconRect().width()*.25;
        const QRectF core=fence.contentIconRect().adjusted(inset,inset,-inset,-inset);
        const QRect pixels(qRound(core.x()*d),qRound(core.y()*d),qRound(core.width()*d),qRound(core.height()*d));
        check(fenceIdle.copy(pixels)==fenceHover.copy(pixels),"hover does not magnify or recolor the icon artwork");
        if(fenceStyle==IconVisualStyle::Native&&qFuzzyCompare(scale,1.)) {
            QDir().mkpath("artifacts");surface.grab().save(QString("artifacts/icon-hover-match-%1.png").arg(d));
        }
        desktop.setSelected(true);fence.setSelected(true);
        check(desktop.grab().toImage().copy(top)==fence.grab().toImage().copy(top),
              "selected fence hover retains the same compact desktop outline");
        desktop.setSelected(false);fence.setSelected(false);
        sendState(desktop,QEvent::Leave);sendState(fence,QEvent::Leave);
        check(desktop.grab().toImage()==desktopIdle&&fence.grab().toImage()==fenceIdle,
              "leaving both icon surfaces restores their idle pixels");
    }
}

static int runIconAppearanceTest(const QString &root)
{
    checkIconLabelOnWhite();
    QSettings s; s.setValue("smartSpace/autoStart",false);s.setValue("systemMonitor/autoStart",false);s.sync();
    const QString path=root+"/sample.txt";
    {QFile f(path); f.open(QIODevice::WriteOnly);f.write("sample");}
    DesktopItem item=DesktopItem::fromPath(path);
    QPixmap source(64,64);source.fill(QColor("#20c070"));item.icon=QIcon(source);
    DesktopIcon icon(item);icon.show();settle();
    check(icon.visualStyle()==IconVisualStyle::Native,"unconfigured icons retain native rendering");
    const qreal d=icon.devicePixelRatioF();
    QImage sheet(QSize(qRound(720*d),qRound(180*d)),QImage::Format_RGB32);sheet.setDevicePixelRatio(d);
    sheet.fill(QColor("#334a62"));QPainter gallery(&sheet);
    int column=0;
    for(qreal scale:{.75,1.,1.75}) {
        icon.setVisualScale(scale);
        icon.setIconAppearance(IconVisualStyle::LiquidPlate,IconSurface::Desktop,QColor("#7199df"),.62);
        const auto normal=icon.dragPixmap();const QImage im=normal.toImage();
        check(qAbs(normal.devicePixelRatioF()-d)<.01,"drag preview retains screen DPR");
        check(icon.rect().contains(icon.plateRect().adjusted(-3,-3,3,3).toAlignedRect()),"plate and shadow fit cell at every scale");
        check(im.pixelColor(im.width()/2,im.height()/2).green()>160,"source icon remains vivid and clear");
        check(im.pixelColor(0,0).alpha()==0,"plate exterior stays transparent");
        int partial=0;for(int y=0;y<im.height();++y)for(int x=0;x<im.width();++x)
            if(im.pixelColor(x,y).alpha()>0 && im.pixelColor(x,y).alpha()<255) ++partial;
        check(partial>30,"glass and rounded edges have fractional alpha");
        check(icon.dragPixmap().cacheKey()==normal.cacheKey(),"repeated rendering reuses cached preview");
        icon.render(&gallery,QPoint(column*140,15),QRegion(),QWidget::DrawChildren);++column;
        icon.setCut(true);const auto cut=icon.dragPixmap().toImage();
        qint64 normalAlpha=0,cutAlpha=0;
        for(int y=0;y<im.height();++y)for(int x=0;x<im.width();++x){normalAlpha+=im.pixelColor(x,y).alpha();cutAlpha+=cut.pixelColor(x,y).alpha();}
        check(normalAlpha>0&&cutAlpha<normalAlpha*.45&&cutAlpha>normalAlpha*.38,"cut fades the complete icon canvas, including its background");
        check(cut.pixelColor(cut.width()/2,cut.height()/2).alpha()<120,"cut source opacity retained");
        icon.setCut(false);
    }
    icon.setVisualScale(1.);icon.setSelected(true);icon.render(&gallery,QPoint(440,15),QRegion(),QWidget::DrawChildren);
    icon.setSelected(false);QEvent hover(QEvent::Enter);QApplication::sendEvent(&icon,&hover);
    icon.render(&gallery,QPoint(530,15),QRegion(),QWidget::DrawChildren);icon.setCut(true);icon.render(&gallery,QPoint(620,15),QRegion(),QWidget::DrawChildren);
    gallery.end();QDir().mkpath("artifacts");sheet.save(QString("artifacts/liquid-icons-%1.png").arg(d));
    icon.hide();
    checkMatchingIconHover(item);
    {
        DesktopCanvas canvas;canvas.showAndActivate();settle(150);
        canvas.configureIconAppearance(&icon,IconSurface::Desktop);
        check(icon.visualStyle()==IconVisualStyle::LiquidPlate,"desktop defaults to liquid");
        canvas.configureIconAppearance(&icon,IconSurface::Fence);
        check(icon.visualStyle()==IconVisualStyle::Native,"fence defaults to native");
        canvas.showIconAppearanceDialog();settle(100);
        FencesSettingsWindow *window=nullptr;
        for(auto *w:QApplication::topLevelWidgets())if(auto *candidate=qobject_cast<FencesSettingsWindow *>(w))window=candidate;
        auto *form=window?window->findChild<QWidget *>("iconAppearanceDialog"):nullptr;
        check(form!=nullptr,"icon settings are embedded in the unified window");
        if(form){
            form->findChild<QCheckBox *>("fenceIconPlates")->setChecked(true);
            form->findChild<QSlider *>("iconGlassStrength")->setValue(73);
            form->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Apply)->click();
        }
        canvas.configureIconAppearance(&icon,IconSurface::Fence);
        check(icon.visualStyle()==IconVisualStyle::LiquidPlate,"fence opt-in takes effect immediately");
        check(IconAppearance::load().strength==73 && IconAppearance::load().fencePlates,"appearance persists independently of layout");
    }
    {DesktopCanvas next;next.configureIconAppearance(&icon,IconSurface::Fence);
     check(icon.visualStyle()==IconVisualStyle::LiquidPlate,"appearance survives canvas recreation");}
    {QFile f(root+"/.bashrc");f.open(QIODevice::WriteOnly);f.write("x");}
    check(FileClipboard::uniqueTargetPath(root,".bashrc").endsWith("/.bashrc (1)"),"hidden file collisions preserve basename without duplicate suffix");
    return failures?1:0;
}
