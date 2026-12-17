#include "DockFaces.h"
#include "ReadableIcon.h"
#include "StartQilin.h"
#include "StartIconPreference.h"
#include "PetEntry.h"
#include "TaskbarPetLayout.h"
#include "StationMetrics.h"
#include "CohesiveGlass.h"
#include "GlassCorners.h"
#include "WallpaperBackdrop.h"
#include <QPainter>
#include <QPainterPath>
#include <QMouseEvent>
#include <QEvent>
#include <QContextMenuEvent>
#include <QSettings>
#include <QStandardPaths>
#include <QFontMetrics>
#include <QDateTime>
#include <QGridLayout>
#include <QCursor>
#include <QScreen>
#include <QGuiApplication>
#include <QtMath>
#include <QIcon>
#include <QMenu>

namespace {
QFont metricFont(int pixels, bool bold = false)
{
    QFont font(QStringLiteral("DejaVu Sans Mono"));
    font.setPixelSize(pixels);
    font.setBold(bold);
    return font;
}

QPixmap iconPixmap(const QIcon &icon, int logical, qreal dpr)
{
    const int px = qMax(1, qCeil(logical * dpr));
    QPixmap pix = icon.pixmap(QSize(px, px));
    pix.setDevicePixelRatio(dpr);
    return pix;
}

void drawSlotHover(QPainter &p, const QRect &rect, bool hovered, bool down)
{
    if (!hovered && !down)
        return;
    p.setPen(Qt::NoPen);
    p.setBrush(down ? QColor(0, 0, 0, 40) : QColor(255, 255, 255, 40));
    p.drawRoundedRect(rect.adjusted(1, 2, -1, -2), 10, 10);
}
}

HoverSlot::HoverSlot(QWidget *parent)
    : QAbstractButton(parent)
{
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    setAutoFillBackground(false);
    setAttribute(Qt::WA_Hover, true);
}

void HoverSlot::enterEvent(QEvent *event)
{
    hovered_ = true;
    update();
    QAbstractButton::enterEvent(event);
}

void HoverSlot::leaveEvent(QEvent *event)
{
    hovered_ = false;
    update();
    QAbstractButton::leaveEvent(event);
}

void HoverSlot::paintHover(QPainter &p) const
{
    drawSlotHover(p, rect(), hovered_ || hasFocus(), isDown());
}

StartOrbButton::StartOrbButton(QWidget *parent)
    : HoverSlot(parent), art_(std::make_unique<StartQilin>())
{
    setObjectName(QStringLiteral("start"));
    setFixedSize(40, 40);
    setToolTip(QStringLiteral("开始菜单"));
    reload();
}

StartOrbButton::~StartOrbButton() = default;

void StartOrbButton::reload()
{
    pet_ = StartIconPreference::pet(QSettings(StartIconPreference::path(), QSettings::IniFormat));
    if (pet_)
        idle_ = art_->render(StartQilin::Rest, 0);
    update();
}

void StartOrbButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    paintHover(p);
    const QRectF target = StartQilin::targetRect(QRectF(rect()));
    if (pet_ && !idle_.isNull()) {
        p.drawPixmap(target, idle_, QRectF(idle_.rect()));
        return;
    }
    const qreal diameter = qMin(30, height() - 8);
    QRectF face(0, 0, diameter, diameter);
    face.moveCenter(QRectF(rect()).center());
    QRadialGradient base(face.center() - QPointF(5, 6), diameter * .9);
    base.setColorAt(0, QColor("#9ad7ff"));
    base.setColorAt(1, QColor("#1d4e89"));
    p.setPen(QPen(QColor(219, 246, 255, 180), .8));
    p.setBrush(base);
    p.drawEllipse(face);
    if (!art_->silhouette().isEmpty()) {
        QPainterPath glyph;
        glyph.addPolygon(art_->silhouette());
        glyph.closeSubpath();
        const QRectF bounds = glyph.boundingRect();
        const qreal scale = diameter * .68 / qMax(bounds.width(), bounds.height());
        p.translate(face.center());
        p.scale(scale, scale);
        p.translate(-bounds.center());
        p.fillPath(glyph, QColor("#effcff"));
        return;
    }
    const QPixmap logo = QIcon::fromTheme(QStringLiteral("kylin-startmenu")).pixmap(128, 128);
    if (!logo.isNull())
        p.drawPixmap(face.adjusted(3, 3, -3, -3), logo, QRectF(logo.rect()));
}

void StartOrbButton::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        emit leftClicked();
        event->accept();
        return;
    }
    if (event->button() == Qt::RightButton) {
        emit rightClicked(event->globalPos());
        event->accept();
        return;
    }
    QAbstractButton::mousePressEvent(event);
}

TaskSlotButton::TaskSlotButton(QWidget *parent)
    : HoverSlot(parent)
{
    setFixedSize(40, 40);
}

void TaskSlotButton::setTask(const DockTask &task, const QIcon &icon)
{
    task_ = task;
    icon_ = icon;
    setToolTip(task.title);
    update();
}

void TaskSlotButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    paintHover(p);
    const qreal dpr = devicePixelRatioF();
    const int logical = 32;
    QPixmap pix = iconPixmap(icon_, logical, dpr);
    if (!pix.isNull())
        pix = readableIcon(pix);
    const QRect iconRect((width() - logical) / 2, (height() - logical) / 2 - 1, logical, logical);
    if (!pix.isNull())
        p.drawPixmap(iconRect, pix);
    if (task_.urgent) {
        p.setPen(QPen(QColor(62, 45, 12, 200), .85));
        p.setBrush(QColor("#ffca3a"));
        p.drawEllipse(QPointF(iconRect.right() - 2, iconRect.top() + 2), 3, 3);
    }
    if (task_.running) {
        const QColor color = task_.active ? QColor("#3184d4") : QColor("#adb6bf");
        const int bottom = height() - 5;
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        if (task_.windows.size() > 1) {
            QRect bar((width() - 12) / 2, bottom - 1, 12, 3);
            p.drawRoundedRect(bar, 1.5, 1.5);
        } else if (task_.active) {
            QRect bar((width() - 12) / 2, bottom - 1, 12, 3);
            p.drawRoundedRect(bar, 1.5, 1.5);
        } else {
            p.drawEllipse(QRect((width() - 4) / 2, bottom - 2, 4, 4));
        }
    }
}

void TaskSlotButton::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        emit leftClicked();
        event->accept();
        return;
    }
    if (event->button() == Qt::RightButton) {
        emit menuRequested(event->globalPos());
        event->accept();
        return;
    }
    QAbstractButton::mousePressEvent(event);
}

SystemIconButton::SystemIconButton(QWidget *parent)
    : HoverSlot(parent)
{
    setFixedSize(25, 36);
}

void SystemIconButton::setTrayItem(const TrayItem &item)
{
    item_ = item;
    setObjectName(QStringLiteral("tray-") + item.id);
    setToolTip(item.title.isEmpty() ? item.iconName : item.title);
    update();
}

void SystemIconButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    paintHover(p);
    const int size = 16;
    QPixmap pix = iconPixmap(item_.icon(), size, devicePixelRatioF());
    if (invert_ && !pix.isNull())
        pix = readableIcon(pix);
    if (!pix.isNull())
        p.drawPixmap(QRect((width() - size) / 2, (height() - size) / 2, size, size), pix);
}

void SystemIconButton::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        emit leftClicked();
        event->accept();
        return;
    }
    if (event->button() == Qt::RightButton) {
        emit rightClicked(event->globalPos());
        event->accept();
        return;
    }
    QAbstractButton::mousePressEvent(event);
}

MetricsFace::MetricsFace(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("aiStationReadout"));
    setAttribute(Qt::WA_TransparentForMouseEvents);
    const QFontMetrics number(metricFont(11, true)), small(metricFont(10)), normal(metricFont(11));
    labelWidth_ = normal.horizontalAdvance(QStringLiteral("TEMP"));
    valueWidth_ = number.horizontalAdvance(QStringLiteral("150°C"));
    thermalWidth_ = qMax(labelWidth_ + 4 + valueWidth_, small.horizontalAdvance(QStringLiteral("PEAK 150°C")));
    numberWidth_ = normal.horizontalAdvance(QStringLiteral("9999"));
    unitWidth_ = normal.horizontalAdvance(QStringLiteral("MB/s"));
    relayout();
}

void MetricsFace::relayout()
{
    networkX_ = showHeat_ ? thermalWidth_ + 17 : 0;
    setFixedWidth((showHeat_ ? thermalWidth_ + 17 : 0) + (showNet_ ? 11 + numberWidth_ + 3 + unitWidth_ + 16 : 0));
    setFixedHeight(36);
    setVisible(showHeat_ || showNet_);
    update();
}

void MetricsFace::setChannels(bool temperature, bool bandwidth)
{
    showHeat_ = temperature;
    showNet_ = bandwidth;
    relayout();
}

void MetricsFace::setValues(double tempC, double peakC, double downBps, double upBps, bool netValid)
{
    const QStringList next{
        tempC >= 0 ? QString::number(qRound(tempC)) + QStringLiteral("°C") : QStringLiteral("—"),
        QStringLiteral("PEAK ") + (peakC >= 0 ? QString::number(qRound(peakC)) + QStringLiteral("°C") : QStringLiteral("—")),
        netValid ? StationMetrics::rate(downBps) : QStringLiteral("—"),
        netValid ? StationMetrics::rate(upBps) : QStringLiteral("—")};
    if (next != lines_) {
        lines_ = next;
        update();
    }
}

void MetricsFace::paintEvent(QPaintEvent *)
{
    if (lines_.size() != 4)
        return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const int top = (height() - 28) / 2;
    if (showHeat_) {
        p.setFont(metricFont(11));
        p.setPen(QColor("#94a3b8"));
        p.drawText(QRect(0, top, labelWidth_, 15), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("TEMP"));
        p.setFont(metricFont(11, true));
        p.setPen(QColor("#fcd34d"));
        p.drawText(QRect(labelWidth_ + 4, top, valueWidth_, 15), Qt::AlignRight | Qt::AlignVCenter, lines_[0]);
        p.setFont(metricFont(10));
        p.setPen(QColor("#64748b"));
        p.drawText(QRect(0, top + 15, thermalWidth_, 13), Qt::AlignLeft | Qt::AlignVCenter, lines_[1]);
        if (showNet_) {
            p.setPen(QColor("#334155"));
            p.drawLine(thermalWidth_ + 8, (height() - 20) / 2, thermalWidth_ + 8, (height() + 20) / 2);
        }
    }
    for (int i = 0; showNet_ && i < 2; ++i) {
        const QColor ink(i == 0 ? "#22d3ee" : "#94a3b8");
        const qreal cy = top + (i == 0 ? 7.5 : 21.5), cx = networkX_ + 3, dir = i == 0 ? 1 : -1;
        p.setPen(QPen(ink, 1.15, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(QPointF(cx, cy - dir * 3), QPointF(cx, cy + dir * 3));
        p.drawLine(QPointF(cx - 2.2, cy + dir * .8), QPointF(cx, cy + dir * 3));
        p.drawLine(QPointF(cx + 2.2, cy + dir * .8), QPointF(cx, cy + dir * 3));
        const auto cells = lines_[i + 2].split(QLatin1Char(' '));
        p.setFont(metricFont(11));
        p.setPen(ink);
        const QRect row(networkX_ + 11, top + (i == 0 ? 0 : 15), numberWidth_, i == 0 ? 15 : 13);
        p.drawText(row, Qt::AlignRight | Qt::AlignVCenter, cells.value(0));
        p.drawText(QRect(row.right() + 4, row.top(), unitWidth_, row.height()), Qt::AlignLeft | Qt::AlignVCenter,
                   cells.value(1));
    }
}

ClockFace::ClockFace(QWidget *parent)
    : HoverSlot(parent)
{
    const QFontMetrics small(metricFont(10)), large(metricFont(12, true));
    const int width = qMax(small.horizontalAdvance(QStringLiteral("12/30 周四")),
                           large.horizontalAdvance(QStringLiteral("23:59")))
                      + 4;
    setFixedSize(width, 36);
    setToolTip(QStringLiteral("日历"));
    refresh();
}

void ClockFace::refresh()
{
    const auto now = QDateTime::currentDateTime();
    const QStringList weeks{QStringLiteral("周一"), QStringLiteral("周二"), QStringLiteral("周三"),
                            QStringLiteral("周四"), QStringLiteral("周五"), QStringLiteral("周六"),
                            QStringLiteral("周日")};
    const QString nextTime = now.toString(QStringLiteral("HH:mm"));
    const QString nextDate = now.toString(QStringLiteral("MM/dd ")) + weeks[now.date().dayOfWeek() - 1];
    if (time_ != nextTime || dateText_ != nextDate) {
        time_ = nextTime;
        dateText_ = nextDate;
        update();
    }
}

void ClockFace::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::TextAntialiasing);
    paintHover(p);
    const int top = (height() - 28) / 2;
    p.setFont(metricFont(12, true));
    p.setPen(QColor("#e2e8f0"));
    p.drawText(QRect(0, top, width(), 15), Qt::AlignRight | Qt::AlignVCenter, time_);
    p.setFont(metricFont(10));
    p.setPen(QColor("#94a3b8"));
    p.drawText(QRect(0, top + 15, width(), 13), Qt::AlignRight | Qt::AlignVCenter, dateText_);
}

void ClockFace::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        emit leftClicked();
        event->accept();
        return;
    }
    QAbstractButton::mousePressEvent(event);
}

AiOrbButton::AiOrbButton(QWidget *parent)
    : HoverSlot(parent)
{
    setObjectName(QStringLiteral("aiStationOrb"));
    setFixedSize(36, 36);
    setToolTip(QStringLiteral("AI小站 · 右键截图与设置"));
    reload();
}

void AiOrbButton::reload()
{
    const QString id = PetEntry::activeCharacter();
    const QString path = id.isEmpty() ? PetEntry::icon(QStringLiteral("claude")) : PetEntry::icon(id);
    face_ = path.isEmpty() ? QPixmap() : QPixmap(path);
    update();
}

void AiOrbButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    paintHover(p);
    const qreal size = qMin(30, height() - 6);
    const QPointF c(width() / 2., height() / 2.);
    const QRectF r = face_.isNull() ? QRectF(c.x() - size / 2, c.y() - size / 2, size, size)
                                    : TaskbarPetLayout::portrait(rect());
    if (!face_.isNull()) {
        p.save();
        p.setClipPath(TaskbarPetLayout::bust(r));
        p.drawPixmap(r, face_, QRectF(face_.rect()));
        p.restore();
        return;
    }
    p.setPen(QPen(QColor(219, 246, 255, 180), .8));
    p.setBrush(QColor("#7c6ceb"));
    p.drawEllipse(r);
    QFont font = p.font();
    font.setPixelSize(10);
    font.setBold(true);
    p.setFont(font);
    p.setPen(Qt::white);
    p.drawText(r, Qt::AlignCenter, QStringLiteral("AI"));
}

void AiOrbButton::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        emit leftClicked();
        event->accept();
        return;
    }
    QAbstractButton::mousePressEvent(event);
}

void AiOrbButton::contextMenuEvent(QContextMenuEvent *event)
{
    QMenu menu(this);
    menu.addAction(QStringLiteral("打开 AI小站"), this, [this] { emit leftClicked(); });
    menu.addAction(QStringLiteral("AI小站设置…"), this, [this] { emit preferencesRequested(); });
    menu.addSeparator();
    menu.addAction(QStringLiteral("现在截图"), this, [this] { emit captureRequested(250); });
    menu.addAction(QStringLiteral("延时 3 秒截图"), this, [this] { emit captureRequested(3000); });
    menu.exec(event->globalPos());
}

CapsuleBar::CapsuleBar(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("liquidSystemCapsule"));
    setAttribute(Qt::WA_TranslucentBackground);
    setFixedHeight(36);
}

void CapsuleBar::setSeparatorXs(const QVector<int> &xs)
{
    if (separators_ != xs) {
        separators_ = xs;
        update();
    }
}

void CapsuleBar::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(100, 116, 139, 150), 1));
    p.setBrush(QColor(10, 16, 23, 135));
    p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 11, 11);
    p.setPen(QColor("#334155"));
    for (int x : separators_)
        p.drawLine(x, (height() - 20) / 2, x, (height() + 20) / 2);
}

TrayDrawer::TrayDrawer(QWidget *parent)
    : QWidget(parent, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setFocusPolicy(Qt::NoFocus);
}

void TrayDrawer::present(const QVector<TrayItem> &items, const QPoint &above, int columns)
{
    items_ = items;
    columns_ = qMax(1, columns);
    qDeleteAll(findChildren<SystemIconButton *>());
    auto *grid = qobject_cast<QGridLayout *>(layout());
    if (!grid) {
        grid = new QGridLayout(this);
        grid->setContentsMargins(10, 8, 10, 8);
        grid->setSpacing(4);
    }
    while (QLayoutItem *item = grid->takeAt(0))
        delete item;
    const int cols = columns_;
    for (int i = 0; i < items_.size(); ++i) {
        auto *button = new SystemIconButton(this);
        button->setTrayItem(items_[i]);
        button->setInvertSymbolic(true);
        const QString id = items_[i].id;
        connect(button, &SystemIconButton::leftClicked, this, [this, id, button] {
            emit activateItem(id, button->mapToGlobal(button->rect().center()));
            hide();
        });
        connect(button, &SystemIconButton::rightClicked, this, [this, id](const QPoint &pos) {
            emit menuItem(id, pos);
        });
        grid->addWidget(button, i / cols, i % cols);
    }
    const int rows = qMax(1, (items_.size() + cols - 1) / cols);
    resize(cols * 29 + 20, rows * 40 + 16);
    move(above.x(), above.y() - height() - 8);
    show();
    raise();
}

void TrayDrawer::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(148, 163, 184, 90), 1));
    p.setBrush(QColor(12, 18, 28, 210));
    p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 14, 14);
}

bool TrayDrawer::event(QEvent *event)
{
    if (event->type() == QEvent::MouseButtonPress) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (!rect().contains(mouse->pos())) {
            hide();
            return true;
        }
    }
    return QWidget::event(event);
}
