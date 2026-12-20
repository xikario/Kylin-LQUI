#include "DockHoverBubble.h"
#include "../../../shared/effects/EffectsPolicy.h"
#include <QApplication>
#include <QCursor>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QLinearGradient>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPolygonF>
#include <QScreen>
#include <QWindow>
#include <cmath>

namespace {
constexpr int kStripH=56;
constexpr int kPillH=32;
constexpr qreal kRadius=11;
constexpr qreal kPad=13;
constexpr qreal kGap=7;
constexpr qreal kBadgePad=6;
constexpr qreal kBadgeH=19;
constexpr qreal kBadgeRadius=9.5;
constexpr qreal kArrowW=9;
constexpr qreal kArrowH=5;
constexpr qreal kTau=0.045;
constexpr qreal kTauOp=0.055;

QPainterPath pillWithPointer(const QRectF &pill, qreal arrowX, bool above)
{
    const qreal l=pill.left();
    const qreal t=pill.top();
    const qreal ri=pill.right();
    const qreal b=pill.bottom();
    const qreal r=qMin(kRadius, qMin(pill.width(), pill.height())*0.5);
    const qreal d=r*2.0;
    const qreal half=kArrowW*0.5;
    const qreal minAx=l+r+half+1.0;
    const qreal maxAx=ri-r-half-1.0;
    const qreal ax=(minAx<=maxAx)?qBound(minAx, l+arrowX, maxAx):(l+ri)*0.5;

    QPainterPath path;
    path.moveTo(l+r, t);
    if(!above){
        path.lineTo(ax-half, t);
        path.lineTo(ax, t-kArrowH);
        path.lineTo(ax+half, t);
    }
    path.lineTo(ri-r, t);
    path.arcTo(QRectF(ri-d, t, d, d), 90.0, -90.0);
    path.lineTo(ri, b-r);
    path.arcTo(QRectF(ri-d, b-d, d, d), 0.0, -90.0);
    if(above){
        path.lineTo(ax+half, b);
        path.lineTo(ax, b+kArrowH);
        path.lineTo(ax-half, b);
    }
    path.lineTo(l+r, b);
    path.arcTo(QRectF(l, b-d, d, d), 270.0, -90.0);
    path.lineTo(l, t+r);
    path.arcTo(QRectF(l, t, d, d), 180.0, -90.0);
    path.closeSubpath();
    return path;
}
}

DockHoverBubble::DockHoverBubble()
    : QWidget(nullptr, Qt::ToolTip|Qt::FramelessWindowHint|Qt::WindowStaysOnTopHint|Qt::WindowDoesNotAcceptFocus|Qt::NoDropShadowWindowHint)
{
    setObjectName(QStringLiteral("liquidDockHoverBubble"));
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setAutoFillBackground(false);
    setProperty("doNotAnimate", true);
    setFocusPolicy(Qt::NoFocus);
    m_hideTimer.setSingleShot(true);
    m_hideTimer.setInterval(80);
    connect(&m_hideTimer, &QTimer::timeout, this, [this]{
        m_targetOpacity=0;
        if(!m_animated){hideImmediate();return;}
        if(!m_frame.isActive()){m_clock.restart();m_frame.start();}
        publish();
    });
    m_frame.setTimerType(Qt::PreciseTimer);
    m_frame.setInterval(16);
    connect(&m_frame, &QTimer::timeout, this, [this]{tick();});
    m_guard.setInterval(100);
    connect(&m_guard, &QTimer::timeout, this, [this]{checkPointer();});
}

QFont DockHoverBubble::titleFont() const
{
    QFont f=font();
    if(f.family().isEmpty())f.setFamily(QStringLiteral("Noto Sans CJK SC"));
    f.setWeight(QFont::Medium);
    const qreal dpi=qMax(1, logicalDpiY());
    f.setPointSizeF(12.5*72.0/dpi);
    return f;
}

QFont DockHoverBubble::badgeFont() const
{
    QFont f=font();
    if(f.family().isEmpty())f.setFamily(QStringLiteral("Noto Sans CJK SC"));
    const qreal dpi=qMax(1, logicalDpiY());
    f.setPointSizeF(11.0*72.0/dpi);
    return f;
}

QString DockHoverBubble::badgeLabel() const
{
    if(m_windows>1)return QStringLiteral("%1 个窗口").arg(m_windows);
    if(m_windows==1)return QStringLiteral("运行中");
    return QString();
}

void DockHoverBubble::publish()
{
    setProperty("bubbleTitle", m_title);
    setProperty("bubbleWindows", m_windows);
    setProperty("bubbleRunning", m_frame.isActive());
    setProperty("bubbleStripMoves", m_stripMoves);
}

void DockHoverBubble::measureTargets(const QRect &stripRect, const QRect &anchorGlobal)
{
    const QFontMetricsF titleFm(titleFont());
    const QFontMetricsF badgeFm(badgeFont());
    const QString badge=badgeLabel();
    const qreal badgeW=badge.isEmpty()?0:kBadgePad+badgeFm.horizontalAdvance(badge)+kBadgePad;
    const qreal extra=badge.isEmpty()?0:kGap+badgeW;
    const qreal maxW=qMax(8.0, qreal(stripRect.width())-8.0);
    const qreal minW=qMin(48.0, maxW);
    qreal titleW=titleFm.horizontalAdvance(m_title);
    qreal width=kPad+std::ceil(titleW)+extra+kPad+2.0;
    if(width>maxW){
        const qreal avail=qMax(8.0, maxW-kPad-kPad-extra-2.0);
        titleW=std::ceil(titleFm.horizontalAdvance(titleFm.elidedText(m_title, Qt::ElideRight, int(avail))));
        width=kPad+titleW+extra+kPad+2.0;
    }
    m_targetW=qBound(minW, width, maxW);
    const qreal anchorCenter=qreal(anchorGlobal.center().x())-qreal(stripRect.x());
    m_targetX=qBound(4.0, anchorCenter-m_targetW*0.5, qreal(stripRect.width())-m_targetW-4.0);
    m_targetArrow=qBound(12.0, anchorCenter-m_targetX, m_targetW-12.0);
}

void DockHoverBubble::showFor(QWidget *panel, const QRect &anchorGlobal, const QString &title, int windowCount, bool animated, QWidget *anchorWidget)
{
    m_hideTimer.stop();
    if(!panel||title.trimmed().isEmpty()){hideImmediate();return;}
    const QString prevTitle=m_title;
    const int prevWindows=m_windows;
    const int prevStripMoves=m_stripMoves;
    m_panel=panel;
    m_anchorWidget=anchorWidget;
    m_hasAnchorWidget=(anchorWidget!=nullptr);
    m_title=title.trimmed();
    m_windows=windowCount;
    m_animated=animated;

    QScreen *screen=QGuiApplication::screenAt(panel->mapToGlobal(panel->rect().center()));
    if(!screen)screen=QGuiApplication::primaryScreen();
    if(!screen)return;

    const QRect panelGlobal(panel->mapToGlobal(QPoint()), panel->size());
    const QRect screenGeom=screen->geometry();
    int left=panelGlobal.left()-48;
    int width=panelGlobal.width()+96;
    int top=panelGlobal.top()-kStripH-4;
    m_above=true;
    if(top<screenGeom.top()){
        top=panelGlobal.bottom()+1+4;
        m_above=false;
    }
    const int x=qMax(screenGeom.left(), left);
    const int right=qMin(screenGeom.right(), left+width-1);
    const QRect stripRect(QPoint(x, top), QPoint(right, top+kStripH-1));
    if(!isVisible()||geometry()!=stripRect){
        setGeometry(stripRect);
        ++m_stripMoves;
    }

    measureTargets(stripRect, anchorGlobal);
    if(isVisible()&&prevTitle==m_title&&prevWindows==m_windows&&prevStripMoves==m_stripMoves
        &&qAbs(m_targetX-m_curX)<0.25&&qAbs(m_targetW-m_curW)<0.25
        &&qAbs(m_targetArrow-m_curArrow)<0.25&&qAbs(1.0-m_opacity)<0.01&&m_targetOpacity>=0.99){
        if(!m_guard.isActive())m_guard.start();
        return;
    }
    if(!isVisible()||m_opacity<0.05||!animated){
        m_curX=m_targetX;
        m_curW=m_targetW;
        m_curArrow=m_targetArrow;
    }
    if(!animated){
        m_opacity=m_targetOpacity=1.0;
        m_frame.stop();
        show();
        if(!m_guard.isActive())m_guard.start();
        publish();
        update();
        return;
    }
    m_targetOpacity=1.0;
    if(!isVisible())show();
    if(!m_guard.isActive())m_guard.start();
    if(!m_frame.isActive()){
        m_clock.restart();
        m_frame.start();
    }
    publish();
    update();
}

void DockHoverBubble::scheduleHide()
{
    m_hideTimer.start(80);
}

void DockHoverBubble::hideImmediate()
{
    m_hideTimer.stop();
    m_frame.stop();
    m_guard.stop();
    m_anchorWidget.clear();
    m_hasAnchorWidget=false;
    m_opacity=0;
    m_targetOpacity=0;
    m_title.clear();
    m_windows=0;
    publish();
    hide();
}

void DockHoverBubble::checkPointer()
{
    if(!isVisible()){m_guard.stop();return;}
    if(!m_panel||!m_panel->isVisible()||QApplication::mouseButtons()!=Qt::NoButton||QApplication::activePopupWidget()!=nullptr){
        hideImmediate();
        return;
    }
    for(QWindow *win:QGuiApplication::topLevelWindows()){
        if(!win||!win->isVisible())continue;
        const QByteArray cls=win->metaObject()->className();
        if(win->inherits("ThumbnailView")||cls.contains("Thumbnail")||cls.contains("Preview")){
            hideImmediate();
            return;
        }
    }
    if(!m_hasAnchorWidget)return;
    const QPoint cursor=QCursor::pos();
    const QRect panelRect(m_panel->mapToGlobal(QPoint()), m_panel->size());
    if(!panelRect.adjusted(-4, -4, 4, 4).contains(cursor)){
        m_hideTimer.stop();
        m_targetOpacity=0;
        if(!m_animated){hideImmediate();return;}
        if(!m_frame.isActive()){m_clock.restart();m_frame.start();}
        publish();
        return;
    }
    if(m_anchorWidget&&m_anchorWidget->isVisible()){
        const QRect anchorRect(m_anchorWidget->mapToGlobal(QPoint()), m_anchorWidget->size());
        if(!anchorRect.adjusted(-6, -4, 6, 4).contains(cursor)&&!m_hideTimer.isActive()&&m_targetOpacity>0.0)
            scheduleHide();
    }else if(m_targetOpacity>0.0&&!m_hideTimer.isActive()){
        scheduleHide();
    }
}

void DockHoverBubble::tick()
{
    if(!m_panel){hideImmediate();return;}
    const qreal dt=qBound(0.001, m_clock.restart()/1000.0, 0.05);
    const qreal a=1.0-std::exp(-dt/kTau);
    const qreal aOp=1.0-std::exp(-dt/kTauOp);
    m_curX+=(m_targetX-m_curX)*a;
    m_curW+=(m_targetW-m_curW)*a;
    m_curArrow+=(m_targetArrow-m_curArrow)*a;
    m_opacity+=(m_targetOpacity-m_opacity)*aOp;
    const bool settled=qAbs(m_targetX-m_curX)<0.25&&qAbs(m_targetW-m_curW)<0.25
        &&qAbs(m_targetArrow-m_curArrow)<0.25&&qAbs(m_targetOpacity-m_opacity)<0.01;
    if(settled){
        m_curX=m_targetX;
        m_curW=m_targetW;
        m_curArrow=m_targetArrow;
        m_opacity=m_targetOpacity;
        m_frame.stop();
        publish();
        if(m_targetOpacity<=0.001){m_guard.stop();hide();}
        else update();
        return;
    }
    publish();
    update();
}

void DockHoverBubble::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    // Clear the full translucent strip first so fast gliding never leaves trails on X11/FTG340.
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    painter.fillRect(rect(), Qt::transparent);
    if(m_opacity<=0.001||m_curW<=1.0)return;
    painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setOpacity(m_opacity);
    painter.translate(0, (1.0-m_opacity)*(m_above?4.0:-4.0));

    const qreal pillTop=m_above?qreal(kStripH-kPillH-12):12.0;
    const QRectF pill(m_curX, pillTop, m_curW, kPillH);
    const QPainterPath body=pillWithPointer(pill, m_curArrow, m_above);

    const bool light=LquiEffects::lightGlass();
    const QColor fill=light?QColor(246,250,255,232):QColor(22,32,46,224);
    const QColor rim=light?QColor(20,38,58,42):QColor(255,255,255,64);
    const QColor inner=light?QColor(255,255,255,230):QColor(255,255,255,86);
    const QColor text=light?QColor(QStringLiteral("#142230")):QColor(QStringLiteral("#f4f8fd"));
    const QColor badgeFill=light?QColor(15,118,110,30):QColor(255,255,255,36);
    const QColor badgeText=light?QColor(QStringLiteral("#0f766e")):QColor(QStringLiteral("#cde4fa"));
    const QColor shadow=light?QColor(15,23,42,22):QColor(0,0,0,58);

    painter.setPen(Qt::NoPen);
    for(int i=3;i>=1;--i){
        QColor s=shadow;
        s.setAlpha(qMax(1, shadow.alpha()*i/4));
        painter.setBrush(s);
        painter.drawPath(body.translated(0, 0.7*i));
    }

    painter.setBrush(fill);
    painter.setPen(QPen(rim, 1.0));
    painter.drawPath(body);

    painter.save();
    painter.setClipPath(body);
    painter.setPen(Qt::NoPen);
    QLinearGradient sheen(pill.topLeft(), QPointF(pill.left(), pill.top()+12));
    sheen.setColorAt(0, inner);
    sheen.setColorAt(1, Qt::transparent);
    painter.setBrush(sheen);
    QPainterPath sheenPath;
    sheenPath.addRoundedRect(pill, kRadius, kRadius);
    painter.drawPath(sheenPath);
    painter.restore();

    const QString badge=badgeLabel();
    const QFont tFont=titleFont();
    const QFont bFont=badgeFont();
    const QFontMetricsF titleFm(tFont);
    const QFontMetricsF badgeFm(bFont);
    const qreal badgeW=badge.isEmpty()?0:kBadgePad+badgeFm.horizontalAdvance(badge)+kBadgePad;
    const qreal extra=badge.isEmpty()?0:kGap+badgeW;
    const qreal avail=qMax(8.0, m_curW-kPad-kPad-extra);
    const QString label=titleFm.horizontalAdvance(m_title)<=avail+0.5
        ? m_title
        : titleFm.elidedText(m_title, Qt::ElideRight, int(std::ceil(avail)));
    QRectF textRect(pill.left()+kPad, pill.top(), m_curW-kPad-kPad-extra, pill.height());
    painter.setFont(tFont);
    painter.setPen(text);
    painter.drawText(textRect, Qt::AlignVCenter|Qt::AlignLeft, label);
    if(!badge.isEmpty()){
        const QRectF badgeRect(pill.right()-kPad-badgeW, pill.center().y()-kBadgeH*0.5, badgeW, kBadgeH);
        QPainterPath badgePath;
        badgePath.addRoundedRect(badgeRect, kBadgeRadius, kBadgeRadius);
        painter.setPen(Qt::NoPen);
        painter.setBrush(badgeFill);
        painter.drawPath(badgePath);
        painter.setFont(bFont);
        painter.setPen(badgeText);
        painter.drawText(badgeRect, Qt::AlignCenter, badge);
    }
}
