#include "CohesiveGlass.h"
#include <QApplication>
#include <QDebug>
#include <QPainter>
#include <QTemporaryDir>
#include <cmath>
#include <cstdlib>

static void check(bool pass, const char *message)
{
    if (!pass) { qCritical() << message; std::exit(1); }
}

static qreal luminance(QColor color)
{
    auto linear = [](qreal v) { return v <= .04045 ? v/12.92 : std::pow((v+.055)/1.055, 2.4); };
    return .2126*linear(color.redF()) + .7152*linear(color.greenF()) + .0722*linear(color.blueF());
}

int main(int argc, char **argv)
{
    QTemporaryDir config;
    qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
    QApplication app(argc, argv);
    const QRect panel(0,0,128,80);
    LiquidOpticsRenderer renderer;
    QImage wallpaper(panel.size()*3, QImage::Format_RGB32);
    wallpaper.fill(QColor(70,70,70));
    wallpaper.setDevicePixelRatio(3.);
    renderer.setWallpaper(wallpaper);
    const auto render = [&] { return renderer.renderPanel(panel,24); };
    const auto circular = render();
    if (app.arguments().contains("--gpu") && !renderer.usedGpu()) return 77;
    check(circular.size()==wallpaper.size() && circular.devicePixelRatio()==3., "device pixel dimensions");
    // Coverage uses a 1 physical-pixel band (aa = 1/viewportScale). At 3x that
    // is ±1/6 logical px, so samples 0.26–0.32 px outside stay fully clear.
    int checked = 0;
    for (int y=0; y<72; ++y) for (int x=0; x<72; ++x) {
        const qreal d = std::hypot((x+.5)/3.-24, (y+.5)/3.-24)-24;
        if (d>.26 && d<.32) {
            check(qAlpha(circular.pixel(x,y))==0, "AA band is one physical pixel");
            ++checked;
        }
    }
    check(checked>5, "DPR test must probe the antialiasing band");

    for (qreal dpr : {1.0, 1.25, 1.5, 1.561}) {
        const QSize logical(128, 80);
        QImage scaled(QSize(qMax(1, qRound(logical.width()*dpr)),
                            qMax(1, qRound(logical.height()*dpr))), QImage::Format_RGB32);
        scaled.fill(QColor(70,70,70));
        scaled.setDevicePixelRatio(dpr);
        LiquidOpticsRenderer dprRenderer;
        dprRenderer.setWallpaper(scaled);
        const QImage card = dprRenderer.renderPanel(QRect(QPoint(), logical), 24);
        check(card.width()==qRound(logical.width()*dpr) && card.height()==qRound(logical.height()*dpr),
              "physical size equals qRound(logical * dpr)");
        int last = -1;
        bool rising = true;
        bool sawRamp = false;
        const int steps = qMax(8, qRound(24 * dpr));
        for (int i = 0; i < steps; ++i) {
            const int a = qAlpha(card.pixel(qBound(0, i, card.width()-1),
                                            qBound(0, i, card.height()-1)));
            if (last >= 0) {
                rising &= a + 2 >= last;
                if (last > 0 && last < 255 && a != last) sawRamp = true;
            }
            last = a;
        }
        check(rising && qAlpha(card.pixel(0, 0))==0 &&
              qAlpha(card.pixel(card.width()/2, card.height()/2))>200,
              "corner alpha increases monotonically without a hard cut");
        Q_UNUSED(sawRamp);
    }

    renderer.setCornerExponent(-1.);
    check(render()==circular, "exponent lower bound and default");
    renderer.setCornerExponent(3.);
    const QImage squircle = render();
    check(squircle!=circular, "exponent must change coverage");
    check(qAlpha(squircle.pixel(12,32))<qAlpha(circular.pixel(12,32)), "squircle corner span");
    renderer.setCornerExponent(8.);
    const auto upper = render();
    renderer.setCornerExponent(20.);
    check(render()==upper && upper!=squircle, "exponent upper bound");

    renderer.setCornerExponent(3.);
    renderer.setGrain(true);
    const auto grained = render();
    check(grained!=squircle && render()==grained, "grain must be deterministic and opt-in");
    int sum=0, changed=0;
    for (int y=0; y<grained.height(); ++y) for (int x=0; x<grained.width(); ++x) {
        const QRgb before=squircle.pixel(x,y), after=grained.pixel(x,y);
        check(qAlpha(after)==qAlpha(before) && qAbs(qRed(after)-qRed(before))<=2, "bounded grain, stable alpha");
        if (x>=160 && x<224 && y>=96 && y<144) {
            const int delta=qRed(after)-qRed(before);
            sum+=delta; changed+=(delta!=0);
        }
    }
    check(changed>500 && std::abs(sum)<=64*48/2, "micro-grain has negligible mean over full tiles");
    renderer.setGrain(false);
    renderer.setAmbientTint(Qt::red);
    const QColor base=squircle.pixelColor(192,120), tint=render().pixelColor(192,120);
    check(tint.red()==base.red() && tint.green()<base.green() && luminance(tint)<luminance(base),
          "ambient tint adds hue without lifting the body");
    renderer.setAmbientTint(Qt::blue, -1.);
    check(render()==squircle, "disabled tint restores original pixels");

    QImage split(256,80,QImage::Format_RGB32);
    split.fill(QColor(130,50,30));
    { QPainter painter(&split); painter.fillRect(128,0,128,80,Qt::white); }
    renderer.setWallpaper(split);
    check(renderer.sampledBackdropTint(panel)==QColor(130,50,30), "sample only popup region");
    const auto white=panel.translated(128,0);
    check(!renderer.sampledBackdropTint(white).isValid(), "neutral backdrop clears ambient tint");
    CohesiveGlass::renderPopup(renderer,panel);
    const auto popup=CohesiveGlass::renderPopup(renderer,white);
    LiquidOpticsRenderer fresh; fresh.setWallpaper(split);
    check(CohesiveGlass::renderPopup(fresh,white)==popup, "a new wallpaper must clear previous tint");
    const qreal ink=luminance(QColor("#eef3fa"));
    for (int y=28;y<52;++y) for (int x=32;x<96;++x)
        check((ink+.05)/(luminance(popup.pixelColor(x,y))+.05)>=7., "7:1 contrast over the grained popup body");
    qInfo() << "PASS viewportScale, corner coverage, deterministic grain, ambient tint and popup contrast; GPU" << renderer.usedGpu();
}
