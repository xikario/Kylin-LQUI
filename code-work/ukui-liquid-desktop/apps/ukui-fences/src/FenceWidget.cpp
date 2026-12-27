#include "DesktopScreenLayout.h"
#include "LiquidDialog.h"
#include <QPointer>
#include "PointerEffect.h"
#include "../../../shared/effects/EffectsPolicy.h"
#include <QPaintEvent>
#include <memory>
#include "FenceWidget.h"
#include "GlassFinish.h"
#include "FenceMaterial.h"
#include "CohesiveGlass.h"
#include "LiquidPopup.h"
#include <QDebug>
#include <QElapsedTimer>
#include "DesktopIcon.h"
#include "DesktopCanvas.h"
#include "FileClipboard.h"
#include "MenuStyle.h"
#include "Palette.h"
#include "VideoWallpaperRegion.h"

#include <QPainter>
#include <QPixmapCache>
#include <QPainterPath>
#include <QMouseEvent>
#include <QContextMenuEvent>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDragLeaveEvent>
#include <QDropEvent>
#include <QDateTime>
#include <QMimeData>
#include <QUrl>
#include <QDrag>
#include <QMenu>
#include <QAction>
#include <QActionGroup>
#include <QScrollBar>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QColorDialog>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QFileDialog>
#include <QStandardPaths>
#include <QPropertyAnimation>
#include <QWheelEvent>
#include <QUuid>
#include <QStringList>
#include <QKeyEvent>
#include <QProcess>
#include <QCoreApplication>
#include <QTimer>
#include <QCursor>
#include <QRadialGradient>
#include <algorithm>

#include <QFontDatabase>
#include <QFormLayout>
#include <QComboBox>
#include <QSpinBox>
#include <QDialogButtonBox>
#include <QDialog>
#include <QPushButton>
#include <QCheckBox>
#include <QLabel>
#include <QSignalBlocker>
#include <QRegion>
#include <QtMath>

namespace {

constexpr const char *kInternalFileDragMime =
    "application/x-ukui-fences-file-drag";

// The 34-DIP header is also a persisted collapsed height. Keep the hit box
// and geometry stable; center the lighter glyph further inside the glass rim.
constexpr int kFoldInset = 21;
constexpr int kFoldHitWidth = 36;

void paintFold(QPainter &p, QPointF center, QColor ink, qreal expansion, bool hot)
{
    p.save();
    p.translate(center);
    if (hot) {
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255,255,255,33));
        p.drawRoundedRect(QRectF(-12,-11,24,22),8,8);
    }
    p.rotate(180*expansion);
    ink.setAlphaF(ink.alphaF()*(hot ? 1. : .84));
    p.setPen(QPen(ink,1.5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    const QPointF points[] = {{-4.5,-2.25},{0,2.25},{4.5,-2.25}};
    p.drawPolyline(points,3);
    p.restore();
}

QPixmap titleBadge(const QIcon &icon, const QString &name, int side, qreal dpr)
{
    const QString key = QStringLiteral("lqui-fence-title-art:%1:%2:%3:%4:%5")
        .arg(icon.cacheKey()).arg(QIcon::themeName(), name).arg(side).arg(dpr);
    QPixmap badge;
    if (QPixmapCache::find(key, &badge)) return badge;
    // Resolve again on a theme switch, including an icon missing in the old theme.
    const auto art = name.isEmpty() ? icon : QIcon::fromTheme(name, QIcon(":/fence-icons/orbit.svg"));
    const QRect tile(0, 0, side, side);
    badge = QPixmap(QSize(qRound(side * dpr), qRound(side * dpr)));
    badge.setDevicePixelRatio(dpr);
    badge.fill(Qt::transparent);
    QPainter p(&badge);
    p.setRenderHint(QPainter::Antialiasing);
    if (art.isNull()) {
        p.setPen(QPen(QColor(255, 255, 255, 120), 1));
        p.setBrush(QColor(255, 255, 255, 30));
        p.drawRoundedRect(QRectF(tile).adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
    } else {
        art.paint(&p, tile);
    }
    p.end();
    QPixmapCache::insert(key, badge);
    return badge;
}

QString normalizedStoredPath(const QString &path)
{
    if (path.startsWith(QLatin1String("computer://")) ||
        path.startsWith(QLatin1String("trash://")))
        return path;

    return QFileInfo(path).absoluteFilePath();
}

bool sameStoredPath(const QString &a, const QString &b)
{
    return normalizedStoredPath(a) == normalizedStoredPath(b);
}

void addExistingDirectory(QStringList &paths, const QString &path)
{
    if (path.trimmed().isEmpty())
        return;

    const QString clean = QDir::cleanPath(path);
    if (!clean.isEmpty() && QFileInfo(clean).isDir() && !paths.contains(clean))
        paths.append(clean);
}

QString expandedUserDirValue(QString value)
{
    value = value.trimmed();
    if (value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"')))
        value = value.mid(1, value.size() - 2);
    if (value.startsWith(QLatin1Char('\'')) && value.endsWith(QLatin1Char('\'')))
        value = value.mid(1, value.size() - 2);
    value.replace(QStringLiteral("$HOME"), QDir::homePath());
    value.replace(QStringLiteral("${HOME}"), QDir::homePath());
    return value;
}

QString primaryDesktopDirectory()
{
    QStringList paths;
    addExistingDirectory(paths,
        QStandardPaths::writableLocation(QStandardPaths::DesktopLocation));

    QFile file(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
               + "/user-dirs.dirs");
    if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        while (!file.atEnd()) {
            const QString line = QString::fromUtf8(file.readLine()).trimmed();
            if (line.startsWith(QLatin1String("XDG_DESKTOP_DIR="))) {
                addExistingDirectory(paths,
                    expandedUserDirValue(line.section(QLatin1Char('='), 1)));
                break;
            }
        }
    }

    addExistingDirectory(paths, QDir::homePath() + "/桌面");
    addExistingDirectory(paths, QDir::homePath() + "/Desktop");
    return paths.isEmpty() ? QDir::homePath() : paths.first();
}

} // namespace

// ── 构造 ─────────────────────────────────────────────────

FenceWidget::FenceWidget(const QString &title,
                         const QRect   &geo,
                         QWidget       *parent)
    : QWidget(parent)
    , m_id(QUuid::createUuid().toString(QUuid::WithoutBraces).left(8))
    , m_title(title)
{
    // Same rule as LiquidDesklet: canvas children keep the 24-bit visual or
    // this UKUI/X11 compositor drops the whole window (invisible fences).
    setAttribute(Qt::WA_TranslucentBackground, false);
    setAttribute(Qt::WA_NoSystemBackground, false);
    setAttribute(Qt::WA_OpaquePaintEvent, false);
    setAutoFillBackground(false);
    setAcceptDrops(true);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setGeometry(geo);
    m_iconViewport = new QWidget(this);
    m_iconViewport->setAttribute(Qt::WA_TranslucentBackground, false);
    m_iconViewport->setAttribute(Qt::WA_NoSystemBackground, false);
    m_iconViewport->setAttribute(Qt::WA_OpaquePaintEvent, false);
    m_iconViewport->setAutoFillBackground(false);
    m_iconViewport->setMouseTracking(true);
    m_iconViewport->installEventFilter(this);
    m_iconViewport->show();
    m_columnScroll = new QScrollBar(Qt::Horizontal, this);
    m_columnScroll->setObjectName("fenceColumnScroll");
    m_columnScroll->setAccessibleName("横向浏览分区文件");
    m_columnScroll->setFocusPolicy(Qt::NoFocus);
    m_columnScroll->setStyleSheet("QScrollBar:horizontal{background:transparent;height:12px;margin:0;}"
        "QScrollBar::handle:horizontal{background:rgba(220,228,240,68);border-radius:3px;min-width:28px;margin:3px 0;}"
        "QScrollBar::handle:horizontal:hover{background:rgba(235,242,252,175);}"
        "QScrollBar::add-line:horizontal,QScrollBar::sub-line:horizontal{width:0;}"
        "QScrollBar::add-page:horizontal,QScrollBar::sub-page:horizontal{background:transparent;}");
    m_columnScroll->hide();
    connect(m_columnScroll, &QScrollBar::valueChanged, this, [this] { layoutIcons(); });
    m_expandedH = qMax(TITLE_H + 60, geo.height());
    m_glassPointerEffect = new PointerEffect(this, [this](const QPoint &pos, bool inside) {
        inside = inside && m_liquidGlassEnabled;
        const qreal target = inside ? 1.0 : 0.0;
        const qreal step = frameSeconds(m_glassHoverClock);
        const qreal next = !isVisible() ? 0.0 : smoothToward(m_glassHover, target, step);
        if (next == target) m_glassHoverClock.invalidate();
        if (pos != m_glassPointer || next != m_glassHover) {
            const QPainterPath rim = fenceShapePath(true);
            QRegion damage;
            if (m_glassHover > 0) damage |= pointerRimDamage(rim, m_glassPointer, 110);
            if (next > 0) damage |= pointerRimDamage(rim, pos, 110);
            const QRect foldArea(width()-kFoldHitWidth,0,kFoldHitWidth,TITLE_H);
            if (foldArea.contains(pos) || foldArea.contains(m_glassPointer.toPoint())) damage |= foldArea;
            m_glassPointer = pos;
            m_glassHover = next;
            if (!damage.isEmpty()) update(damage);
        }
        return next != target;
    });
    m_glassPointerEffect->setEnabled(m_liquidGlassEnabled && LquiEffects::pointerLight());
    LquiEffects::onChanged(this,[this]{ m_glassPointerEffect->setEnabled(m_liquidGlassEnabled && LquiEffects::pointerLight()); });
    m_reorderTimer=new QTimer(this);m_reorderTimer->setSingleShot(true);m_reorderTimer->setInterval(180);
    connect(m_reorderTimer,&QTimer::timeout,this,[this]{
        if(m_reorderTarget<0)return;
        m_reorderPreview=reorderedIcons(m_reorderPaths,m_reorderTarget);
        m_animateReorder=true;layoutIcons();m_animateReorder=false;
    });
}

void FenceWidget::setLiquidGlassEnabled(bool enabled)
{
    m_liquidGlassEnabled = enabled;
    if (!enabled) m_glassHover = 0;
    m_glassPointerEffect->setEnabled(enabled && LquiEffects::pointerLight());
    updateShapeMask();
    invalidateGlassCache();
}

void FenceWidget::invalidateGlassCache()
{
    m_glassImage = {};
    m_glassGeometry = {};
    update();
}

QColor FenceWidget::readableInk(const QColor &preferred) const
{
    if (!m_liquidGlassEnabled || m_glassImage.isNull()) return preferred;
    // Older layouts persisted a near-white colour even when only the title
    // size changed. Preserve the user's ink on disk and on compatible glass.
    const bool light = LquiEffects::lightGlass();
    const QColor body = light ? QColor(204, 206, 210) : QColor(68, 70, 73);
    const QColor visible = Palette::mix(body, preferred, preferred.alphaF());
    if (Palette::contrast(visible, body) >= Palette::SecondaryTextContrast)
        return preferred;
    return light ? QColor(20, 34, 48) : QColor(238, 243, 250);
}

// ── 属性设置 ─────────────────────────────────────────────

void FenceWidget::setTitle(const QString &t)
{
    m_title = t;
    update();
    emit titleChanged(t);
}

void FenceWidget::setFenceColor(const QColor &c)
{
    m_color = c;
    update();
    emit fenceColorChanged(c);
}

void FenceWidget::setLocked(bool locked)
{
    m_locked = locked;
    update();
}

void FenceWidget::setIconScale(qreal scale)
{
    m_iconScale = qBound<qreal>(0.75, scale, 1.75);
    for (auto *icon : m_icons)
        icon->setVisualScale(m_iconScale);
    layoutIcons();
}

void FenceWidget::setIconFontFamily(const QString &family)
{
    m_inheritedIconFontFamily = family;
    if (m_hasLocalFont) return; // 有独立配置时不被全局覆盖
    for (auto *icon : m_icons)
        icon->setFontFamily(family);
}

void FenceWidget::setIconFontSize(int size)
{
    m_inheritedIconFontSize = qBound(8, size, 24);
    if (m_hasLocalFont) return;
    for (auto *icon : m_icons)
        icon->setFontSize(m_inheritedIconFontSize);
}

void FenceWidget::setIconFontColor(const QColor &color)
{
    m_inheritedIconFontColor = color;
    if (m_hasLocalFont) return;
    for (auto *icon : m_icons)
        icon->setFontColor(color);
}

void FenceWidget::setIconFontBold(bool bold)
{
    m_inheritedIconFontBold = bold;
    if (m_hasLocalFont) return;
    for (auto *icon : m_icons)
        icon->setFontBold(bold);
}

void FenceWidget::setIconFontItalic(bool italic)
{
    m_inheritedIconFontItalic = italic;
    if (m_hasLocalFont) return;
    for (auto *icon : m_icons)
        icon->setFontItalic(italic);
}

void FenceWidget::setTitleIconPath(const QString &path)
{
    m_titleIconPath = path;
    m_titleIconThemeName.clear();
    if (!path.isEmpty() && QFile::exists(path))
        m_titleIcon = QIcon(path);
    else
        m_titleIcon = QIcon();
    update();
    emit geometryChanged();
    emit titleIconChanged();
}

void FenceWidget::setTitleIconThemeName(const QString &name)
{
    m_titleIconThemeName = name.trimmed();
    m_titleIconPath.clear();
    m_titleIcon = m_titleIconThemeName.isEmpty() ? QIcon()
        : QIcon::fromTheme(m_titleIconThemeName, QIcon(":/fence-icons/orbit.svg"));
    update();
    emit geometryChanged();
    emit titleIconChanged();
}

bool FenceWidget::confirmClearTitleIcon(QWidget *parent)
{
    if (!hasTitleIcon()) return false;
    QPointer<FenceWidget> guard(this);
    const auto answer = LiquidDialog::question(parent ? parent : this,
        "清除分区图标", QString("清除“%1”的标题图标？\n分区及其中的文件不受影响。")
            .arg(m_title), QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (guard && answer == QMessageBox::Yes) {
        guard->setTitleIconPath(QString());
        return true;
    }
    return false;
}

void FenceWidget::setTitleTextColor(const QColor &color)
{
    if (!color.isValid()) return;
    m_hasTitleFont = true;
    m_titleFontColor = color;
    update();
}

void FenceWidget::setEditMode(bool edit)
{
    m_editMode = edit;
    if (!edit) cancelPointerInteraction();
    // 编辑模式下图标穿透鼠标事件，让 Fence 可整体拖动
    for (auto *ic : m_icons)
        ic->setAttribute(Qt::WA_TransparentForMouseEvents, edit);
    if (m_embeddedWidget)
        m_embeddedWidget->setAttribute(Qt::WA_TransparentForMouseEvents, edit);
    setCursor(edit ? Qt::SizeAllCursor : Qt::ArrowCursor);
    update();
}

void FenceWidget::cancelPointerInteraction()
{
    const bool geometryActive = m_dragging || m_resizing;
    const bool active = geometryActive || m_columnPanStart >= 0 || mouseGrabber() == this;
    m_columnPanStart = -1;
    m_dragging = false;
    m_resizing = false;
    m_resizeEdge = None;
    m_snapGuides.clear();
    if (mouseGrabber() == this)
        releaseMouse();
    if (active)
        update();
    if (geometryActive) {
        if (!m_collapsed)
            m_expandedH = height();
        emit geometryChanged();
    }
}

void FenceWidget::hideEvent(QHideEvent *e)
{
    cancelPointerInteraction();
    QWidget::hideEvent(e);
}

void FenceWidget::focusOutEvent(QFocusEvent *e)
{
    cancelPointerInteraction();
    QWidget::focusOutEvent(e);
}

bool FenceWidget::event(QEvent *e)
{
    if (e && e->type() == QEvent::UngrabMouse)
        cancelPointerInteraction();
    return QWidget::event(e);
}

void FenceWidget::setEmbeddedWidget(QWidget *widget)
{
    if (m_embeddedWidget == widget) return;
    if (m_embeddedWidget)
        m_embeddedWidget->deleteLater();
    m_embeddedWidget = widget;
    if (!widget) {
        m_iconViewport->show();
        layoutIcons();
        return;
    }
    widget->setParent(this);
    m_columnScroll->hide();
    m_iconViewport->hide();
    for (DesktopIcon *icon : m_icons) icon->hide();
    widget->setGeometry(MARGIN, TITLE_H + 4,
                        qMax(0, width() - MARGIN * 2),
                        qMax(0, height() - TITLE_H - 4 - MARGIN));
    widget->setVisible(!m_collapsed);
    widget->raise();
    update();
}

int FenceWidget::expandedHeight() const
{
    if (!m_collapsed && (!m_collapseAnimation ||
        m_collapseAnimation->state() != QAbstractAnimation::Running))
        return qMax(TITLE_H + 60, height());
    return qMax(TITLE_H + 60, m_expandedH);
}

void FenceWidget::setCollapsed(bool c)
{
    if (m_collapsed == c) return;
    const int restoredHeight = expandedHeight();
    const QRect start = geometry();
    if (!m_collapseAnimation) {
        m_collapseAnimation = new QPropertyAnimation(this, "geometry", this);
        connect(m_collapseAnimation, &QPropertyAnimation::finished, this, [this] {
            m_collapseSnapshot = {};
            m_collapseContent = {};
            updateShapeMask();
            layoutIcons();
            update();
            emit geometryChanged();
        });
    }
    m_collapseAnimation->stop();
    m_expandedH = restoredHeight;
    // Capture the expanded panel and its content separately, only once. The
    // panel is revealed like a drawer while the content slides with its lower
    // edge, so no glass rebuild or child relayout happens per frame.
    if (m_collapseSnapshot.isNull()) {
        m_collapsed = false;
        resize(width(), restoredHeight);
        layoutIcons();
        QWidget *content = m_embeddedWidget ? m_embeddedWidget : m_iconViewport;
        if (content && content->isVisible()) {
            // grab() forces DrawWindowBackground even for an unfilled child,
            // baking the system Window palette into this transparent layer.
            // Capture only content; the drawer already paints its glass base.
            const qreal dpr = content->devicePixelRatioF();
            m_collapseContent = QPixmap(QSize(qCeil(content->width()*dpr),
                                             qCeil(content->height()*dpr)));
            m_collapseContent.setDevicePixelRatio(dpr);
            m_collapseContent.fill(Qt::transparent);
            content->render(&m_collapseContent, QPoint(), QRegion(), QWidget::DrawChildren);
            m_collapseContentPos = content->pos();
        }
        m_iconViewport->hide();
        m_columnScroll->hide();
        if (m_embeddedWidget) m_embeddedWidget->hide();
        m_hideCollapseArrow = true;
        m_collapseSnapshot = grab();
        m_hideCollapseArrow = false;
        setProperty("collapseCaptures", property("collapseCaptures").toInt() + 1);
    }
    m_collapsed = c;
    m_iconViewport->hide();
    m_columnScroll->hide();
    if (m_embeddedWidget) m_embeddedWidget->hide();
    setGeometry(start);
    updateShapeMask();
    const int target = c ? TITLE_H : m_expandedH;
    // Smooth critically-damped glide without bottom-strip overshoot stretching.
    // InOutCubic keeps gentle ease-in/out symmetry for both collapsing and expanding.
    m_collapseAnimation->setEasingCurve(QEasingCurve::InOutCubic);
    const int span = qMax(1, m_expandedH - TITLE_H);
    m_collapseAnimation->setDuration(LiquidPopup::Motion::duration(LiquidPopup::Motion::Normal,
        qreal(qAbs(target - height())) / span, 140));
    m_collapseAnimation->setStartValue(start);
    m_collapseAnimation->setEndValue(QRect(x(), y(), width(), target));
    m_collapseAnimation->start();
    update();
}

// ── 图标管理 ─────────────────────────────────────────────

void FenceWidget::applyInheritedIconFont(DesktopIcon *icon)
{
    if (!icon) return;
    icon->setFontFamily(m_inheritedIconFontFamily);
    icon->setFontSize(m_inheritedIconFontSize);
    icon->setFontColor(m_inheritedIconFontColor);
    icon->setFontBold(m_inheritedIconFontBold);
    icon->setFontItalic(m_inheritedIconFontItalic);
}

void FenceWidget::applyLocalIconFont(DesktopIcon *icon)
{
    if (!icon) return;
    icon->setFontFamily(m_localFontFamily);
    icon->setFontSize(m_localFontSize);
    icon->setFontColor(m_localFontColor);
    icon->setFontBold(m_localFontBold);
    icon->setFontItalic(m_localFontItalic);
}

void FenceWidget::applyEffectiveIconFont(DesktopIcon *icon)
{
    if (m_hasLocalFont)
        applyLocalIconFont(icon);
    else
        applyInheritedIconFont(icon);
}

void FenceWidget::setIconSelected(DesktopIcon *icon, bool selected)
{
    if (!icon) return;
    icon->setSelected(selected);
    if (selected)
        m_selectedIcons.insert(icon);
    else
        m_selectedIcons.remove(icon);
}

void FenceWidget::clearIconSelection()
{
    const auto icons = m_selectedIcons.values();
    for (auto *icon : icons)
        if (icon) icon->setSelected(false);
    m_selectedIcons.clear();
}

void FenceWidget::selectAllIcons()
{
    clearIconSelection();
    for (auto *icon : m_icons)
        setIconSelected(icon, true);
}

QStringList FenceWidget::selectedFilePaths() const
{
    QStringList paths;
    for (auto *icon : m_selectedIcons) {
        if (!icon || icon->item().isSystemIcon) continue;
        paths << icon->item().filePath;
    }
    return paths;
}

void FenceWidget::copySelectedIcons(bool move)
{
    const QStringList paths = selectedFilePaths();
    if (!paths.isEmpty())
        FileClipboard::writeFiles(paths, move);
}

void FenceWidget::pasteClipboardFiles()
{
    const QString desktopPath = primaryDesktopDirectory();
    FileClipboard::pasteFilesToDirectoryAsync(desktopPath,this,
        [this](const FileClipboard::PasteResult &result) {

    if (!result.hadFiles())
        return;

    if (!result.failedPaths.isEmpty()) {
        LiquidDialog::warning(this, "粘贴失败",
            QString("有 %1 个项目无法粘贴到分区。").arg(result.failedPaths.size()));
    }

    for (const QString &path : result.placedPaths) {
        DesktopItem item = DesktopItem::fromPath(path);
        if (!item.isValid()) continue;
        addItem(item);
        emit fileDropped(item.filePath);
    }

    if (result.hasPlacedFiles())
        emit filesPasted(result.placedSourcePaths,
                         result.transferredPaths,
                         result.move);

    emit geometryChanged();
    });
}

void FenceWidget::finishNewItem(const QString &path)
{
    const DesktopItem item = DesktopItem::fromPath(path);
    if (!item.isValid())
        return;

    addItem(item);
    DesktopIcon *createdIcon = nullptr;
    for (DesktopIcon *icon : m_icons) {
        if (icon && sameStoredPath(icon->item().filePath, path)) {
            createdIcon = icon;
            break;
        }
    }
    if (!createdIcon)
        return;

    clearIconSelection();
    setIconSelected(createdIcon, true);
    layoutIcons();
    emit fileCreated(path);
    emit geometryChanged();

    QTimer::singleShot(0, createdIcon, [createdIcon] {
        createdIcon->startInlineRename();
    });
}

void FenceWidget::createNewFile(const QString &baseName,
                                const QString &suffix)
{
    QDir dir(primaryDesktopDirectory());
    const QString normalizedSuffix = suffix.startsWith('.')
        ? suffix : QStringLiteral(".") + suffix;
    QString name = baseName + normalizedSuffix;
    int n = 1;
    while (dir.exists(name)) {
        name = QStringLiteral("%1 (%2)%3")
                   .arg(baseName).arg(n++).arg(normalizedSuffix);
    }

    const QString path = dir.absoluteFilePath(name);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        LiquidDialog::warning(this, "新建失败",
                             QString("无法创建 %1。").arg(name));
        return;
    }
    file.close();
    finishNewItem(path);
}

void FenceWidget::createNewDirectory()
{
    QDir dir(primaryDesktopDirectory());
    QString name = QStringLiteral("新建文件夹");
    int n = 1;
    while (dir.exists(name))
        name = QStringLiteral("新建文件夹 (%1)").arg(n++);

    if (!dir.mkdir(name)) {
        LiquidDialog::warning(this, "新建失败",
                             QString("无法创建 %1。").arg(name));
        return;
    }
    finishNewItem(dir.absoluteFilePath(name));
}

void FenceWidget::trashSelectedIcons()
{
    const QStringList paths = selectedFilePaths();
    if (paths.isEmpty()) return;

    if (LiquidDialog::question(this, "移到回收站",
            QString("确定要将选中的 %1 个项目移到回收站吗？").arg(paths.size()))
        != QMessageBox::Yes)
        return;

    FileClipboard::trashFilesAsync(paths, this, [this](const FileClipboard::PasteResult &result) {
        for (const auto &path : result.placedPaths) removeItem(path);
        if (!result.failedPaths.isEmpty())
            LiquidDialog::warning(this, "移到回收站未完成", QString("有 %1 个项目失败或已取消。").arg(result.failedPaths.size()));
        if (!result.placedPaths.isEmpty()) emit filesTrashed(result);
        emit geometryChanged();
    });
}

void FenceWidget::deleteSelectedIconsPermanently()
{
    const QStringList paths = selectedFilePaths();
    if (paths.isEmpty()) return;
    if (LiquidDialog::warning(this, "永久删除",
            QString("确定永久删除选中的 %1 个项目？\n此操作无法撤销。").arg(paths.size()),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    FileClipboard::deleteFilesPermanentlyAsync(paths, this, [this](const FileClipboard::PasteResult &result) {
        for (const auto &path : result.placedPaths) removeItem(path);
        if (!result.placedPaths.isEmpty()) emit filesPermanentlyDeleted(result.placedPaths);
        emit geometryChanged();
        if (!result.failedPaths.isEmpty())
            LiquidDialog::warning(this, "永久删除未完成",
                QString("有 %1 个项目失败或已取消，请检查剩余文件。").arg(result.failedPaths.size()));
    });
}

void FenceWidget::renameFirstSelectedIcon()
{
    if (m_selectedIcons.isEmpty()) return;

    DesktopIcon *icon = *m_selectedIcons.constBegin();
    if (!icon || icon->item().isSystemIcon) return;
    icon->startInlineRename();
}

void FenceWidget::openSelectedIcons()
{
    const auto reported = std::make_shared<bool>(false);
    for (auto *icon : m_selectedIcons) {
        if (!icon) continue;
        icon->item().openAsync(this, [this, reported](bool ok, const QString &error) {
            if (!ok && !*reported) {
                *reported = true;
                LiquidDialog::warning(this, "无法打开项目", error);
            }
        });
    }
}

void FenceWidget::syncCutVisualState(const QSet<QString> &cutPaths)
{
    for (auto *icon : m_icons) {
        if (!icon) continue;
        const QString path = normalizedStoredPath(icon->item().filePath);
        icon->setCut(!icon->item().isSystemIcon && cutPaths.contains(path));
    }
}

void FenceWidget::addItem(const DesktopItem &item)
{
    insertItem(item, m_icons.size());
}

void FenceWidget::insertItem(const DesktopItem &item, int index)
{
    if (hasItem(item.filePath)) return;
    clearReorderPreview(false);

    auto *icon = new DesktopIcon(item, m_iconViewport ? m_iconViewport : this);
    if (auto *canvas=qobject_cast<DesktopCanvas *>(parentWidget()))
        canvas->configureIconAppearance(icon,IconSurface::Fence);
    else
        icon->setIconAppearance(IconVisualStyle::Native,IconSurface::Fence,QColor("#7faee8"),.4);
    icon->setVisualScale(m_iconScale);
    connect(icon, &DesktopIcon::activated, this,
            [this](const DesktopItem &it) {
        it.openAsync(this, [this](bool ok, const QString &error) {
            if (!ok)
                LiquidDialog::warning(this, "无法打开项目", error);
        });
    });
    connect(icon, &DesktopIcon::undoRequested,
            this, [this] { emit undoRequested(); });
    connect(icon, &DesktopIcon::clicked,
            this, [this](DesktopIcon *self, Qt::KeyboardModifiers mods) {
        if (!self) return;
        setFocus(Qt::MouseFocusReason);
        emit interactionStarted(this);

        if (mods & Qt::ControlModifier) {
            setIconSelected(self, !self->isSelected());
        } else if (self->isSelected() && m_selectedIcons.size() > 1) {
            // 保留多选状态，允许直接拖动一组已选图标。
        } else {
            clearIconSelection();
            setIconSelected(self, true);
        }
    });
    connect(icon, &DesktopIcon::copyRequested,
            this, [this](DesktopIcon *self, bool move) {
        if (!self) return;
        setFocus(Qt::MouseFocusReason);
        emit interactionStarted(this);
        if (!self->isSelected()) {
            clearIconSelection();
            setIconSelected(self, true);
        }
        copySelectedIcons(move);
    });
    connect(icon, &DesktopIcon::dragStarted,
            this, [this](DesktopIcon *, QList<QUrl> *urls) {
        if (!urls || m_selectedIcons.size() <= 1) return;
        for (auto *selected : m_selectedIcons) {
            if (!selected || selected->item().isSystemIcon) continue;
            const QUrl url = QUrl::fromLocalFile(selected->item().filePath);
            if (!urls->contains(url))
                urls->append(url);
        }
    });
    connect(icon, &DesktopIcon::dragFinished,this,&FenceWidget::cancelIconReorder);
    connect(icon, &DesktopIcon::fileRemoved,
            this, [this](const QString &path) {
        removeItem(path);
        emit geometryChanged();
    });
    connect(icon, &DesktopIcon::fileRenamed,
            this, [this, icon](const QString &oldPath, const QString &newPath) {
        emit fileRenamedForUndo(oldPath, newPath);
        DesktopItem item = DesktopItem::fromPath(newPath);
        if (item.isValid()) {
            icon->setItem(item);
            applySort();
            layoutIcons();
        }
        emit geometryChanged();
    });
    connect(icon, &DesktopIcon::filesDroppedToTrash,
            this, [this](const FileClipboard::PasteResult &result) {
        for (const QString &path : result.placedPaths)
            removeItem(path);
        emit filesTrashed(result);
        emit geometryChanged();
    });
    m_icons.insert(qBound(0, index, m_icons.size()), icon);
    applySort();
    applyEffectiveIconFont(icon);
    if (item.isSystemIcon && item.filePath == QLatin1String("trash:///"))
        icon->refreshTrashIcon();
    icon->setVisible(!m_collapsed);
    icon->setAttribute(Qt::WA_TransparentForMouseEvents, m_editMode);
    layoutIcons();
    QSet<QString> cutPaths;
    for (const QString &path : FileClipboard::currentCutPaths())
        cutPaths.insert(QFileInfo(path).absoluteFilePath());
    syncCutVisualState(cutPaths);
}

int FenceWidget::dropInsertionIndex(const QPoint &pos) const
{
    const int count = m_icons.size();
    if (count == 0)
        return 0;

    if (m_viewMode == ViewMode::Columns) {
        const auto columns = columnLayout();
        const int x = qMax(0, pos.x() - columns.left + m_columnScroll->value());
        const int y = qMax(0, pos.y() - contentTop());
        const int pitch = listRowHeight() + LIST_ROW_GAP;
        const int column = x / (columns.cellWidth + ICON_GAP);
        const int row = qMin(columns.rows, y / pitch + (y % pitch > listRowHeight() / 2));
        return qMin(count, column * columns.rows + row);
    }

    const int iconW = qRound(ICON_W * m_iconScale);
    const int iconH = qRound(ICON_H * m_iconScale);
    const int stepX = iconW + ICON_GAP;
    const int stepY = iconH + ICON_GAP;
    const int leftInset = magneticContentInset();
    const int cols = iconColumnCount(iconW);

    const int contentY = pos.y() - contentTop() + m_scrollOffset;
    if (contentY < 0)
        return 0;

    // 列表视图：按行高换算成行号，按行中点决定插在该行前还是后
    if (m_viewMode == ViewMode::List) {
        const int rowH = listRowHeight() + LIST_ROW_GAP;
        const int row = contentY / rowH;
        const int withinY = contentY % rowH;
        const int index = row + (withinY > listRowHeight() / 2 ? 1 : 0);
        return qBound(0, index, count);
    }

    const int row = qMax(0, contentY / stepY);
    const int contentX = pos.x() - leftInset;
    if (contentX < 0)
        return qBound(0, row * cols, count);

    const int col = qBound(0, contentX / stepX, cols - 1);
    const int withinX = contentX - col * stepX;
    int index = row * cols + col;
    if (withinX > iconW / 2)
        ++index;

    return qBound(0, index, count);
}

QList<DesktopIcon *> FenceWidget::reorderedIcons(const QStringList &paths,int targetIndex) const
{
    QSet<QString> keys;
    for(const auto &path:paths)keys.insert(normalizedStoredPath(path));
    QList<DesktopIcon *> moving,remaining;
    const int target=qBound(0,targetIndex,m_icons.size());
    int adjusted=target;
    for(int i=0;i<m_icons.size();++i) {
        auto *icon=m_icons[i];
        if(keys.contains(normalizedStoredPath(icon->item().filePath))) {
            moving.append(icon);
            if(i<target)--adjusted;
        } else remaining.append(icon);
    }
    adjusted=qBound(0,adjusted,remaining.size());
    for(auto *icon:moving)remaining.insert(adjusted++,icon);
    if (m_foldersFirst) std::stable_partition(remaining.begin(), remaining.end(), [](DesktopIcon *icon){return icon->item().isDir;});
    return remaining;
}

bool FenceWidget::moveItemsToIndex(const QStringList &paths, int targetIndex)
{
    const auto order=reorderedIcons(paths,targetIndex);
    if(order==m_icons)return false;
    m_icons=order;
    const bool wasSorted = m_sortMode != SortMode::Manual;
    m_sortMode = SortMode::Manual;
    layoutIcons();
    if (wasSorted) emit sortOptionsChanged();
    else emit geometryChanged();
    return true;
}

QStringList FenceWidget::reorderPaths(const QMimeData *mime) const
{
    QStringList paths;
    if(mime->hasFormat("application/x-kyfences-sysicon"))
        paths.append(QString::fromUtf8(mime->data("application/x-kyfences-sysicon")).trimmed());
    else if(mime->hasFormat(kInternalFileDragMime))
        for(const auto &url:mime->urls())if(url.isLocalFile() && !paths.contains(url.toLocalFile()))paths.append(url.toLocalFile());
    return paths;
}

bool FenceWidget::acceptsIconReorder(const QMimeData *mime,QObject *source) const
{
    if(m_collapsed || m_embeddedWidget || !mime)return false;
    if(source && !iconBelongsToThisFence(qobject_cast<DesktopIcon *>(source)))return false;
    const auto paths=reorderPaths(mime);
    if(paths.isEmpty())return false;
    for(const auto &path:paths)if(!hasItem(path))return false;
    return true;
}

void FenceWidget::previewIconReorder(const QMimeData *mime,const QPoint &position)
{
    const auto paths=reorderPaths(mime);const int target=dropInsertionIndex(position);
    if(paths==m_reorderPaths && target==m_reorderTarget)return;
    m_reorderPaths=paths;m_reorderTarget=target;
    if(m_reorderTimer)m_reorderTimer->start();
}

void FenceWidget::clearReorderPreview(bool animate)
{
    if(m_reorderTimer)m_reorderTimer->stop();
    const bool hadPreview=!m_reorderPreview.isEmpty();
    m_reorderPaths.clear();m_reorderPreview.clear();m_reorderTarget=-1;
    if(hadPreview){m_animateReorder=animate;layoutIcons();m_animateReorder=false;}
}

void FenceWidget::cancelIconReorder(){clearReorderPreview(true);}

void FenceWidget::commitIconReorder(const QMimeData *mime,const QPoint &position)
{
    const auto paths=reorderPaths(mime);const int target=dropInsertionIndex(position);
    if(m_reorderTimer)m_reorderTimer->stop();
    m_reorderPaths.clear();m_reorderPreview.clear();m_reorderTarget=-1;
    m_animateReorder=true;
    if(!moveItemsToIndex(paths,target))layoutIcons();
    m_animateReorder=false;
}

void FenceWidget::leaveIconReorder()
{
    // Moving between the fence and a child icon is not leaving the fence.
    QTimer::singleShot(0,this,[this]{
        if(!rect().contains(mapFromGlobal(QCursor::pos())))cancelIconReorder();
    });
}

void FenceWidget::dragLeaveEvent(QDragLeaveEvent *event)
{
    leaveIconReorder();
    event->accept();
}

void FenceWidget::removeItem(const QString &filePath)
{
    clearReorderPreview(false);
    for (int i = 0; i < m_icons.size(); ++i) {
        if (sameStoredPath(m_icons[i]->item().filePath, filePath)) {
            m_selectedIcons.remove(m_icons[i]);
            m_icons[i]->deleteLater();
            m_icons.removeAt(i);
            layoutIcons();
            return;
        }
    }
}

bool FenceWidget::hasItem(const QString &filePath) const
{
    for (auto *ic : m_icons)
        if (sameStoredPath(ic->item().filePath, filePath)) return true;
    return false;
}

QList<DesktopItem> FenceWidget::items() const
{
    QList<DesktopItem> list;
    for (auto *ic : m_icons) list << ic->item();
    return list;
}

// ── 图标布局 ─────────────────────────────────────────────

int FenceWidget::contentTop() const
{
    return TITLE_H + CONTENT_TOP_GAP;
}

int FenceWidget::contentViewportHeight() const
{
    const int bottom = m_viewMode == ViewMode::Columns ? 14 : CONTENT_BOTTOM_GAP;
    return qMax(0, height() - contentTop() - bottom);
}

int FenceWidget::contentRightInset() const
{
    return MARGIN + SCROLLBAR_RESERVED_W;
}

int FenceWidget::iconColumnCount(int iconW) const
{
    const int stepX = iconW + ICON_GAP;
    const int usableW = width() - magneticContentInset() - contentRightInset();
    return qMax(1, (usableW + ICON_GAP) / stepX);
}

int FenceWidget::listRowHeight() const
{
    return qMax(22, qRound(LIST_ROW_H * m_iconScale));
}

FenceWidget::ColumnLayout FenceWidget::columnLayout() const
{
    const int left = magneticContentInset() + 4;
    const int available = qMax(1, width() - left - MARGIN);
    const int gap = ICON_GAP;
    const int visibleColumns = qMax(1, (available + gap) / (qRound(172 * m_iconScale) + gap));
    const int cellWidth = (available + gap) / visibleColumns - gap;
    const int pitch = listRowHeight() + LIST_ROW_GAP;
    int rows = qMax(1, (contentViewportHeight() + LIST_ROW_GAP) / pitch);
    if (m_icons.size() > rows * visibleColumns)
        rows = qMax(1, (contentViewportHeight() - m_columnScroll->sizeHint().height() + LIST_ROW_GAP) / pitch);
    const int count = (m_icons.size() + rows - 1) / rows;
    const int extent = count * (cellWidth + gap) - gap;
    return {left, available, cellWidth, rows, qMax(0, extent - available)};
}

void FenceWidget::setViewMode(ViewMode mode)
{
    if (m_viewMode == mode) return;
    clearReorderPreview(false);
    if (m_columnPanStart >= 0 && mouseGrabber() == this) releaseMouse();
    m_columnPanStart = -1;
    m_viewMode = mode;
    m_scrollOffset = 0;
    { const QSignalBlocker block(m_columnScroll); m_columnScroll->setValue(0); }
    layoutIcons();
    emit viewModeChanged();
}

bool FenceWidget::iconBelongsToThisFence(DesktopIcon *icon) const
{
    return icon && (icon->parentWidget() == this ||
                    icon->parentWidget() == m_iconViewport);
}

void FenceWidget::layoutIcons()
{
    if (!m_collapseSnapshot.isNull()) return;
    if (m_embeddedWidget) {
        m_columnScroll->hide();
        m_iconViewport->hide();
        m_embeddedWidget->setGeometry(
            MARGIN, TITLE_H + 4,
            qMax(0, width() - MARGIN * 2),
            qMax(0, height() - TITLE_H - 4 - MARGIN));
        m_embeddedWidget->setVisible(!m_collapsed);
        update();
        return;
    }
    const bool horizontal = m_viewMode == ViewMode::Columns;
    const bool list = m_viewMode != ViewMode::Grid;
    const int leftInset = magneticContentInset() + (list ? 4 : 0);
    const ColumnLayout columns = horizontal ? columnLayout() : ColumnLayout{};
    const int gridWidth = qRound(ICON_W * m_iconScale);
    const int cellWidth = horizontal ? columns.cellWidth : list
        ? qMax(1, width() - leftInset - contentRightInset() - 4) : gridWidth;
    const int cellHeight = list ? listRowHeight() : qRound(ICON_H * m_iconScale);
    const int rowGap = list ? LIST_ROW_GAP : ICON_GAP;
    const int cols = list ? 1 : iconColumnCount(cellWidth);
    const int rows = horizontal ? columns.rows : (m_icons.size() + cols - 1) / cols;
    m_contentHeight = horizontal ? 0 : qMax(0, rows * (cellHeight + rowGap) - rowGap);
    clampScrollOffset();

    const bool showBar = horizontal && columns.scrollRange > 0 && !m_collapsed;
    const int barHeight = showBar ? m_columnScroll->sizeHint().height() : 0;
    const int viewportH = qMax(0, contentViewportHeight() - barHeight);
    const int viewportW = horizontal ? columns.availableWidth : width();
    m_iconViewport->setGeometry(horizontal ? columns.left : 0, contentTop(), viewportW, viewportH);
    m_iconViewport->setVisible(!m_collapsed && viewportH > 0);
    if (horizontal) {
        const QSignalBlocker block(m_columnScroll);
        m_columnScroll->setRange(0, columns.scrollRange);
        m_columnScroll->setPageStep(columns.availableWidth);
        m_columnScroll->setSingleStep(cellWidth + ICON_GAP);
        const int left = qMax(14,columns.left);
        m_columnScroll->setGeometry(left, contentTop()+viewportH, qMax(0,width()-left-14), barHeight);
    }
    m_columnScroll->setVisible(showBar);
    const QRect visibleRect(0, 0, viewportW, viewportH);
    const auto order=m_reorderPreview.isEmpty()?m_icons:m_reorderPreview;
    for (int i = 0; i < order.size(); ++i) {
        auto *icon=order[i];
        icon->setListMode(list);
        if (list && icon->size() != QSize(cellWidth, cellHeight))
            icon->setFixedSize(cellWidth, cellHeight);
        const int col = horizontal ? i / rows : i % cols;
        const int row = horizontal ? i % rows : i / cols;
        const QPoint pos(col * (cellWidth + ICON_GAP) + (horizontal ? -m_columnScroll->value() : leftInset),
                         row * (cellHeight + rowGap) - m_scrollOffset);
        auto *animation=icon->findChild<QPropertyAnimation *>("fenceReorderAnimation",Qt::FindDirectChildrenOnly);
        if(animation)animation->stop();
        if(m_animateReorder && icon->isVisible() && icon->pos()!=pos) {
            if(!animation){animation=new QPropertyAnimation(icon,"pos",icon);animation->setObjectName("fenceReorderAnimation");}
            animation->setDuration(LiquidPopup::Motion::duration(LiquidPopup::Motion::Fast));animation->setEasingCurve(QEasingCurve::OutCubic);
            animation->setStartValue(icon->pos());animation->setEndValue(pos);animation->start();
        } else icon->move(pos);
        bool moving=false;
        if(!m_reorderPreview.isEmpty())for(const auto &path:m_reorderPaths)
            moving|=sameStoredPath(path,icon->item().filePath);
        icon->setVisible(!m_collapsed && !moving && visibleRect.intersects(QRect(pos,icon->size())));
    }
    update();
}

void FenceWidget::resizeEvent(QResizeEvent *)
{
    if (!m_collapseSnapshot.isNull()) {
        // Follow the drawer frame by frame so the growing body is never
        // covered by the native video until the animation ends.
        VideoWallpaperRegion::publish(this, VideoWallpaperRegion::rounded(QRectF(rect()), 10, devicePixelRatioF()));
        update();
        return;
    }
    updateShapeMask();
    if (m_embeddedWidget) {
        m_embeddedWidget->setGeometry(
            MARGIN, TITLE_H + 4,
            qMax(0, width() - MARGIN * 2),
            qMax(0, height() - TITLE_H - 4 - MARGIN));
        return;
    }
    layoutIcons();
}

bool FenceWidget::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != m_iconViewport || !m_iconViewport)
        return QWidget::eventFilter(watched, event);

    auto toFencePos = [this](const QPoint &pos) {
        return m_iconViewport->pos() + pos;
    };
    auto toFencePosF = [this](const QPointF &pos) {
        return QPointF(m_iconViewport->pos()) + pos;
    };

    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease:
    case QEvent::MouseButtonDblClick:
    case QEvent::MouseMove: {
        auto *mouse = static_cast<QMouseEvent *>(event);
        QMouseEvent forwarded(
            mouse->type(),
            toFencePosF(mouse->localPos()),
            mouse->windowPos(),
            mouse->screenPos(),
            mouse->button(),
            mouse->buttons(),
            mouse->modifiers());
        QCoreApplication::sendEvent(this, &forwarded);
        event->setAccepted(forwarded.isAccepted());
        return forwarded.isAccepted();
    }
    case QEvent::ContextMenu: {
        auto *context = static_cast<QContextMenuEvent *>(event);
        QContextMenuEvent forwarded(
            context->reason(),
            toFencePos(context->pos()),
            context->globalPos(),
            context->modifiers());
        QCoreApplication::sendEvent(this, &forwarded);
        event->setAccepted(forwarded.isAccepted());
        return forwarded.isAccepted();
    }
    case QEvent::Wheel: {
        auto *wheel = static_cast<QWheelEvent *>(event);
        QWheelEvent forwarded(
            toFencePosF(wheel->posF()),
            wheel->globalPosF(),
            wheel->pixelDelta(),
            wheel->angleDelta(),
            wheel->buttons(),
            wheel->modifiers(),
            wheel->phase(),
            wheel->inverted(),
            wheel->source());
        QCoreApplication::sendEvent(this, &forwarded);
        event->setAccepted(forwarded.isAccepted());
        return forwarded.isAccepted();
    }
    default:
        break;
    }

    return QWidget::eventFilter(watched, event);
}

void FenceWidget::clampScrollOffset()
{
    const int viewportH = contentViewportHeight();
    const int maxOffset = qMax(0, m_contentHeight - viewportH);
    m_scrollOffset = qBound(0, m_scrollOffset, maxOffset);
}

void FenceWidget::wheelEvent(QWheelEvent *e)
{
    if (m_viewMode == ViewMode::Columns && !m_collapsed && m_columnScroll->maximum() > 0) {
        const QPoint pixels = e->pixelDelta();
        const QPoint delta = pixels.isNull() ? e->angleDelta() : pixels;
        const int amount = qAbs(delta.x()) >= qAbs(delta.y()) ? delta.x() : delta.y();
        m_columnScroll->setValue(m_columnScroll->value() - (pixels.isNull() ? amount/2 : amount));
        e->accept();
        return;
    }
    if (m_collapsed || m_contentHeight <= contentViewportHeight()) {
        QWidget::wheelEvent(e);
        return;
    }

    m_scrollOffset -= e->angleDelta().y() / 3;
    clampScrollOffset();
    layoutIcons();
    e->accept();
}

// ── 绘制 ─────────────────────────────────────────────────

void FenceWidget::drawHandles(QPainter &p)
{
    // 8个缩放控制点：4角 + 4边中点
    const int w = width(), h = height();
    const QList<QPoint> pts = {
        {0, 0}, {w/2, 0}, {w, 0},
        {0, h/2},          {w, h/2},
        {0, h}, {w/2, h},  {w, h}
    };
    p.setBrush(Qt::white);
    p.setPen(QPen(QColor(0, 120, 215), 1.5));
    for (const QPoint &pt : pts)
        p.drawEllipse(pt, HANDLE_R, HANDLE_R);
}

// ── 吸附对齐计算 ──────────────────────────────────────────

QRect FenceWidget::computeSnappedGeometry(const QRect &proposed) const
{
    m_snapGuides.clear();

    auto *canvas = parentWidget();
    if (!canvas) return proposed;

    // 收集所有兄弟 Fence 的矩形
    QList<QRect> siblingRects;
    const auto children = canvas->findChildren<FenceWidget *>();
    for (auto *sibling : children) {
        if (sibling == this || !sibling->isVisible())
            continue;
        siblingRects.append(sibling->geometry());
    }


    // 屏幕边缘也作为吸附目标
    const auto desktop=qobject_cast<DesktopCanvas *>(canvas);
    const QRect screenRect = desktop?desktop->screenWorkAreaAt(proposed.topLeft()+QPoint(proposed.width()/2,20)):canvas->rect();
    siblingRects.append(screenRect);

    QRect snapped = proposed;

    // 对齐候选：当前矩形的 left/right/top/bottom/centerX/centerY
    // 与目标矩形的 left/right/top/bottom/centerX/centerY 比较

    struct SnapCandidate {
        int delta;       // 需要偏移多少
        int guidePos;    // 辅助线的坐标值
        bool horizontal; // 辅助线是水平(true)还是垂直(false)
        int guideStart;  // 辅助线起点（另一轴）
        int guideEnd;    // 辅助线终点（另一轴）
    };

    int bestDx = SNAP_THRESHOLD + 1;
    int bestDy = SNAP_THRESHOLD + 1;
    QList<SnapCandidate> xCandidates, yCandidates;

    for (const QRect &sr : siblingRects) {
        // ── 水平方向吸附（调整 X）──
        const int myEdgesX[] = { proposed.left(), proposed.right(),
                                 proposed.center().x() };
        const int targetEdgesX[] = { sr.left(), sr.right(),
                                     sr.center().x() };

        for (int myX : myEdgesX) {
            for (int tX : targetEdgesX) {
                int dx = tX - myX;
                if (qAbs(dx) <= SNAP_THRESHOLD && qAbs(dx) <= qAbs(bestDx)) {
                    if (qAbs(dx) < qAbs(bestDx))
                        xCandidates.clear();
                    bestDx = dx;
                    // 垂直辅助线
                    int gStart = qMin(proposed.top(), sr.top());
                    int gEnd   = qMax(proposed.bottom(), sr.bottom());
                    xCandidates.append({dx, tX, false, gStart, gEnd});
                }
            }
        }

        // ── 垂直方向吸附（调整 Y）──
        const int myEdgesY[] = { proposed.top(), proposed.bottom(),
                                 proposed.center().y() };
        const int targetEdgesY[] = { sr.top(), sr.bottom(),
                                     sr.center().y() };

        for (int myY : myEdgesY) {
            for (int tY : targetEdgesY) {
                int dy = tY - myY;
                if (qAbs(dy) <= SNAP_THRESHOLD && qAbs(dy) <= qAbs(bestDy)) {
                    if (qAbs(dy) < qAbs(bestDy))
                        yCandidates.clear();
                    bestDy = dy;
                    // 水平辅助线
                    int gStart = qMin(proposed.left(), sr.left());
                    int gEnd   = qMax(proposed.right(), sr.right());
                    yCandidates.append({dy, tY, true, gStart, gEnd});
                }
            }
        }
    }

    // 应用吸附偏移
    if (qAbs(bestDx) <= SNAP_THRESHOLD) {
        if (m_dragging || (m_resizeEdge & EL)) {
            snapped.translate(bestDx, 0);
        } else if (m_resizeEdge & ER) {
            snapped.setRight(snapped.right() + bestDx);
        }
    }
    if (qAbs(bestDy) <= SNAP_THRESHOLD) {
        if (m_dragging || (m_resizeEdge & ET)) {
            snapped.translate(0, bestDy);
        } else if (m_resizeEdge & EB) {
            snapped.setBottom(snapped.bottom() + bestDy);
        }
    }

    // 生成辅助线（坐标需从父级坐标转到本地坐标）
    if (qAbs(bestDx) <= SNAP_THRESHOLD) {
        for (const auto &c : xCandidates) {
            // 垂直线：x = c.guidePos，转为本地坐标
            int localX = c.guidePos - snapped.left();
            int localY1 = c.guideStart - snapped.top();
            int localY2 = c.guideEnd   - snapped.top();
            m_snapGuides.append(QLine(localX, localY1, localX, localY2));
        }
    }
    if (qAbs(bestDy) <= SNAP_THRESHOLD) {
        for (const auto &c : yCandidates) {
            // 水平线：y = c.guidePos，转为本地坐标
            int localY = c.guidePos - snapped.top();
            int localX1 = c.guideStart - snapped.left();
            int localX2 = c.guideEnd   - snapped.left();
            m_snapGuides.append(QLine(localX1, localY, localX2, localY));
        }
    }

    return DesktopScreenLayout::fit(snapped,screenRect);
}

QRect FenceWidget::applyWallpaperMagnet(const QRect &proposed)
{
    auto *canvas = qobject_cast<DesktopCanvas *>(parentWidget());
    if (m_collapsed)
        return proposed;
    if (canvas && !canvas->wallpaperMagnetEnabled()) {
        m_magneticEdge = MagneticEdge::None;
        m_magneticContour.clear();
        clearMask();
        return proposed;
    }
    if (!canvas || proposed.width() < 120 || proposed.height() < TITLE_H + 30) {
        m_magneticEdge = MagneticEdge::None;
        m_magneticContour.clear();
        clearMask();
        return proposed;
    }

    const QImage image = canvas->renderedWallpaperImage()
        .convertToFormat(QImage::Format_RGB32);
    if (image.isNull()) {
        m_magneticEdge = MagneticEdge::None;
        m_magneticContour.clear();
        clearMask();
        return proposed;
    }

    constexpr int searchRadius = 90;
    constexpr int sampleStep = 5;
    constexpr int gradientHalfWidth = 2;

    struct Candidate {
        MagneticEdge edge = MagneticEdge::None;
        QVector<QPoint> points;
        double score = 0.0;
    };

    auto luminance = [](QRgb pixel) {
        return (qRed(pixel) * 299 + qGreen(pixel) * 587
                + qBlue(pixel) * 114) / 1000;
    };
    auto contrast = [](QRgb a, QRgb b) {
        return (qAbs(qRed(a) - qRed(b))
              + qAbs(qGreen(a) - qGreen(b))
              + qAbs(qBlue(a) - qBlue(b))) / 3;
    };

    auto verticalCandidate = [&](MagneticEdge edge, int edgeX) {
        Candidate result;
        result.edge = edge;
        double total = 0.0;
        int expected = 0;

        for (int y = proposed.top(); y <= proposed.bottom(); y += sampleStep) {
            if (y < 0 || y >= image.height())
                continue;
            ++expected;
            int bestX = -1;
            int bestScore = 0;
            const int from = qMax(gradientHalfWidth,
                                  edgeX - searchRadius);
            const int to = qMin(image.width() - gradientHalfWidth - 1,
                                edgeX + searchRadius);
            for (int x = from; x <= to; ++x) {
                const QRgb a = image.pixel(x - gradientHalfWidth, y);
                const QRgb b = image.pixel(x + gradientHalfWidth, y);
                const int exterior = edge == MagneticEdge::Left
                    ? luminance(a) : luminance(b);
                const int interior = edge == MagneticEdge::Left
                    ? luminance(b) : luminance(a);
                const int diff = contrast(a, b);
                if (interior > 38 || exterior < 58 || diff < 34)
                    continue;
                const int score = diff + (38 - interior) * 2;
                if (score > bestScore) {
                    bestScore = score;
                    bestX = x;
                }
            }
            if (bestX >= 0) {
                result.points.append(QPoint(bestX, y));
                total += bestScore;
            }
        }

        if (expected == 0 ||
            result.points.size() < qRound(expected * 0.68)) {
            result.points.clear();
            return result;
        }
        result.score = total / result.points.size();
        return result;
    };

    auto horizontalCandidate = [&](MagneticEdge edge, int edgeY) {
        Candidate result;
        result.edge = edge;
        double total = 0.0;
        int expected = 0;

        for (int x = proposed.left(); x <= proposed.right(); x += sampleStep) {
            if (x < 0 || x >= image.width())
                continue;
            ++expected;
            int bestY = -1;
            int bestScore = 0;
            const int from = qMax(gradientHalfWidth,
                                  edgeY - searchRadius);
            const int to = qMin(image.height() - gradientHalfWidth - 1,
                                edgeY + searchRadius);
            for (int y = from; y <= to; ++y) {
                const QRgb a = image.pixel(x, y - gradientHalfWidth);
                const QRgb b = image.pixel(x, y + gradientHalfWidth);
                const int exterior = edge == MagneticEdge::Top
                    ? luminance(a) : luminance(b);
                const int interior = edge == MagneticEdge::Top
                    ? luminance(b) : luminance(a);
                const int diff = contrast(a, b);
                if (interior > 38 || exterior < 58 || diff < 34)
                    continue;
                const int score = diff + (38 - interior) * 2;
                if (score > bestScore) {
                    bestScore = score;
                    bestY = y;
                }
            }
            if (bestY >= 0) {
                result.points.append(QPoint(x, bestY));
                total += bestScore;
            }
        }

        if (expected == 0 ||
            result.points.size() < qRound(expected * 0.68)) {
            result.points.clear();
            return result;
        }
        result.score = total / result.points.size();
        return result;
    };

    QList<Candidate> candidates {
        verticalCandidate(MagneticEdge::Left, proposed.left()),
        verticalCandidate(MagneticEdge::Right, proposed.right()),
        horizontalCandidate(MagneticEdge::Top, proposed.top()),
        horizontalCandidate(MagneticEdge::Bottom, proposed.bottom())
    };

    Candidate best;
    for (const Candidate &candidate : candidates) {
        if (!candidate.points.isEmpty() && candidate.score > best.score)
            best = candidate;
    }

    // 本轮未检测到轮廓 —— 清除已有轮廓，恢复方块形状
    if (best.points.isEmpty() || best.score < 95.0) {
        if (m_magneticEdge != MagneticEdge::None) {
            m_magneticEdge = MagneticEdge::None;
            m_magneticContour.clear();
            clearMask();
        }
        return proposed;
    }

    QVector<QPoint> smoothed;
    smoothed.reserve(best.points.size());
    for (int i = 0; i < best.points.size(); ++i) {
        int sumX = 0;
        int sumY = 0;
        int count = 0;
        for (int j = qMax(0, i - 2);
             j <= qMin(best.points.size() - 1, i + 2); ++j) {
            sumX += best.points[j].x();
            sumY += best.points[j].y();
            ++count;
        }
        smoothed.append(QPoint(sumX / count, sumY / count));
    }

    int discontinuities = 0;
    for (int i = 1; i < smoothed.size(); ++i) {
        const int delta = (best.edge == MagneticEdge::Left ||
                           best.edge == MagneticEdge::Right)
            ? qAbs(smoothed[i].x() - smoothed[i - 1].x())
            : qAbs(smoothed[i].y() - smoothed[i - 1].y());
        if (delta > 14)
            ++discontinuities;
    }
    if (discontinuities > qMax(1, smoothed.size() / 12)) {
        // 新轮廓连续性不足 —— 保留已有轮廓不变
        return proposed;
    }

    if (best.edge == MagneticEdge::Left ||
        best.edge == MagneticEdge::Right) {
        smoothed.prepend(QPoint(smoothed.first().x(), proposed.top()));
        smoothed.append(QPoint(smoothed.last().x(), proposed.bottom()));
    } else {
        smoothed.prepend(QPoint(proposed.left(), smoothed.first().y()));
        smoothed.append(QPoint(proposed.right(), smoothed.last().y()));
    }

    QRect adjusted = proposed;
    if (best.edge == MagneticEdge::Left) {
        int minX = smoothed.first().x();
        for (const QPoint &point : smoothed) minX = qMin(minX, point.x());
        adjusted.setLeft(minX);
    } else if (best.edge == MagneticEdge::Right) {
        int maxX = smoothed.first().x();
        for (const QPoint &point : smoothed) maxX = qMax(maxX, point.x());
        adjusted.setRight(maxX);
    } else if (best.edge == MagneticEdge::Top) {
        int minY = smoothed.first().y();
        for (const QPoint &point : smoothed) minY = qMin(minY, point.y());
        adjusted.setTop(minY);
    } else if (best.edge == MagneticEdge::Bottom) {
        int maxY = smoothed.first().y();
        for (const QPoint &point : smoothed) maxY = qMax(maxY, point.y());
        adjusted.setBottom(maxY);
    }

    if (adjusted.width() < 120 || adjusted.height() < TITLE_H + 30)
        return proposed;

    m_magneticEdge = best.edge;
    m_magneticContour.clear();
    for (const QPoint &point : smoothed)
        m_magneticContour.append(point - adjusted.topLeft());
    updateShapeMask();
    return adjusted;
}

void FenceWidget::refreshMagneticContour()
{
    const QRect adjusted = applyWallpaperMagnet(geometry());
    if (adjusted != geometry())
        setGeometry(adjusted);
    updateShapeMask();
    layoutIcons();
    update();
}

QPainterPath FenceWidget::fenceShapePath(bool glass) const
{
    QPainterPath path;
    if (m_collapsed || m_magneticEdge == MagneticEdge::None ||
        m_magneticContour.size() < 2) {
        const qreal inset = glass ? CohesiveGlass::DesktopInset : 0.;
        return GlassFinish::squirclePath(QRectF(rect()).adjusted(inset,inset,-inset,-inset), glass ? FenceMaterial::Radius : 18.);
    }

    if (m_magneticEdge == MagneticEdge::Left) {
        path.moveTo(m_magneticContour.first());
        path.lineTo(width(), 0);
        path.lineTo(width(), height());
        path.lineTo(m_magneticContour.last());
        for (int i = m_magneticContour.size() - 2; i >= 0; --i)
            path.lineTo(m_magneticContour[i]);
    } else if (m_magneticEdge == MagneticEdge::Right) {
        path.moveTo(0, 0);
        path.lineTo(m_magneticContour.first());
        for (int i = 1; i < m_magneticContour.size(); ++i)
            path.lineTo(m_magneticContour[i]);
        path.lineTo(0, height());
    } else if (m_magneticEdge == MagneticEdge::Top) {
        path.moveTo(m_magneticContour.first());
        for (int i = 1; i < m_magneticContour.size(); ++i)
            path.lineTo(m_magneticContour[i]);
        path.lineTo(width(), height());
        path.lineTo(0, height());
    } else {
        path.moveTo(0, 0);
        path.lineTo(width(), 0);
        path.lineTo(m_magneticContour.last());
        for (int i = m_magneticContour.size() - 2; i >= 0; --i)
            path.lineTo(m_magneticContour[i]);
    }
    path.closeSubpath();

    // 异形套索只负责替换被磁吸的一侧；其余边缘仍应遵循标准圆角。
    // 与圆角矩形求交可同时修复右侧/底部直角和窗口 mask 的锯齿外溢。
    const QPainterPath roundedBounds =
        GlassFinish::squirclePath(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), glass ? FenceMaterial::Radius : 18.);
    return path.intersected(roundedBounds).simplified();
}

void FenceWidget::updateShapeMask()
{
    // Reserve only the painted rounded/magnetic panel above the native video,
    // so the corners show live video rather than the canvas poster.
    QRegion painted(fenceShapePath(m_liquidGlassEnabled).toFillPolygon().toPolygon());
    const QRegion core=painted;
    painted |= core.translated(1,0) | core.translated(-1,0)
               | core.translated(0,1) | core.translated(0,-1);
    VideoWallpaperRegion::publish(this, VideoWallpaperRegion::toDevice(painted, devicePixelRatioF()));
    if (m_collapsed || m_magneticEdge == MagneticEdge::None ||
        m_magneticContour.size() < 2) {
        clearMask();
        return;
    }
    QRegion region=core;
    if (m_liquidGlassEnabled) {
        // Keep non-rectangular hit testing but let the smooth optical mask own
        // the last pixel of coverage instead of cutting it with integer QRegion.
        const QRegion original=region;
        region |= original.translated(1,0) | original.translated(-1,0)
                  | original.translated(0,1) | original.translated(0,-1);
    }
    setMask(region);
}

int FenceWidget::magneticContentInset() const
{
    if (m_collapsed || m_magneticEdge != MagneticEdge::Left ||
        m_magneticContour.isEmpty())
        return MARGIN;

    qreal maxX = 0;
    for (const QPointF &point : m_magneticContour)
        maxX = qMax(maxX, point.x());
    return qBound(MARGIN, qCeil(maxX) + MARGIN, width() / 2);
}

void FenceWidget::drawSnapGuides(QPainter &p)
{
    p.save();
    p.setClipping(false);  // 辅助线可能超出自身范围

    QPen pen(QColor(0, 200, 255, 200), 1.5, Qt::DashLine);
    pen.setDashPattern({6, 3});
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    for (const QLine &line : m_snapGuides)
        p.drawLine(line);

    // 吸附点：在线段端点画小菱形标记
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 200, 255, 160));
    for (const QLine &line : m_snapGuides) {
        const QPoint pts[2] = { line.p1(), line.p2() };
        for (const QPoint &pt : pts) {
            const QPoint diamond[4] = {
                pt + QPoint(0, -3),
                pt + QPoint(3,  0),
                pt + QPoint(0,  3),
                pt + QPoint(-3, 0)
            };
            p.drawPolygon(diamond, 4);
        }
    }

    p.restore();
}

void FenceWidget::prepareGlassCache()
{
    if (!m_liquidGlassEnabled) return;
    const QPainterPath bgPath = fenceShapePath(true);
    const bool shaped = !m_collapsed && m_magneticEdge != MagneticEdge::None && m_magneticContour.size() >= 2;
    // Stretch the last panel while the pointer drags; rebuild once on release.
    if (!m_glassImage.isNull() && (m_dragging || m_resizing)) return;
    if (m_glassImage.isNull() || m_glassGeometry != geometry() || m_glassShape != bgPath) {
        if (auto *canvas = qobject_cast<DesktopCanvas *>(parentWidget())) {
            QElapsedTimer timer; timer.start();
            // Keep the analytic shader for ordinary fences. Magnetic contours use
            // their original mask and extend to the widget edge.
            const QRect body = shaped ? rect() : bgPath.boundingRect().toAlignedRect();
            const qreal effectiveRadius = qMin(FenceMaterial::Radius, qMin<qreal>(body.width(), body.height()) * 0.5);
            auto panel = canvas->renderLiquidGlass(body.translated(pos()), effectiveRadius,
                                                   shaped ? bgPath : QPainterPath(), true);
            if (panel.isNull()) return;
            const bool lightGlass = LquiEffects::lightGlass();
            const QPainterPath localPath = bgPath.translated(-body.topLeft());
            if (lightGlass) {
                panel = LiquidMaterial::localReadabilityVeil(panel, localPath, true, 0.44, 8);
                panel = GlassFinish::withEdge(panel, localPath, /*clip=*/false,
                                              shaped ? -1.0 : effectiveRadius, true);
            } else {
                // GPU SDF and the CPU antialiased mask already own coverage.
                panel = GlassFinish::withEdge(GlassFinish::withScrim(panel,GlassFinish::scrim()),
                                              localPath,
                                              /*clip=*/false, shaped ? -1.0 : effectiveRadius, false);
            }
            if (shaped) {
                m_glassImage = panel;
            } else {
                const qreal dpr = panel.devicePixelRatioF();
                const QSize physSize(qMax(1, qRound(width() * dpr)), qMax(1, qRound(height() * dpr)));
                QImage padded(physSize, QImage::Format_ARGB32_Premultiplied);
                padded.setDevicePixelRatio(dpr);
                padded.fill(Qt::transparent);
                { QPainter inset(&padded); inset.drawImage(body.topLeft(), panel); }
                m_glassImage = GlassFinish::withElevation(padded, bgPath, effectiveRadius);
            }
            qInfo().noquote() << QStringLiteral("[glass] fence %1x%2 rebuilt in %3 ms")
                .arg(width()).arg(height()).arg(timer.elapsed());
            setProperty("glassBuilds", property("glassBuilds").toInt() + 1);
            m_glassGeometry = geometry();
            m_glassShape = bgPath;
        }
    }
}

void FenceWidget::paintCollapseDrawer(QPainter &p)
{
    const qreal dpr = m_collapseSnapshot.devicePixelRatio();
    const qreal fullH = m_collapseSnapshot.height() / dpr;
    const qreal w = width(), h = height();
    const QPainterPath clipPath = fenceShapePath(m_liquidGlassEnabled);
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setClipPath(clipPath, Qt::IntersectClip);
    p.drawPixmap(0, 0, m_collapseSnapshot);

    const qreal t = qBound(0.0, (h - TITLE_H) / qMax(1.0, fullH - TITLE_H), 1.0);
    // Clear content cleanly before the drawer closes into the title bar.
    const qreal c = qBound(0.0, (t - 0.20) / 0.65, 1.0);
    const qreal contentAlpha = c * c;
    const qreal slideY = -(1.0 - t) * 10.0;
    if (!m_collapseContent.isNull() && contentAlpha > 0.01 && h > TITLE_H + 4) {
        p.save();
        p.setClipRect(QRectF(0, TITLE_H, w, qMax(0.0, h - TITLE_H)), Qt::IntersectClip);
        p.setOpacity(contentAlpha);
        p.drawPixmap(QPointF(m_collapseContentPos.x(), m_collapseContentPos.y() + slideY), m_collapseContent);
        p.restore();
    }
    p.restore();

    // Stroke a crisp continuous rim matching the resting glass card so the
    // moving bottom edge and corners stay sealed at every height.
    const bool lightGlass = m_liquidGlassEnabled && LquiEffects::lightGlass();
    p.save();
    p.setClipping(false);
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(lightGlass ? QColor(20, 38, 58, 44) : QColor(255, 255, 255, 58), 1.0));
    p.drawPath(clipPath);
    const QRectF bounds = clipPath.boundingRect();
    const qreal radius = qMin(FenceMaterial::Radius, qMin(bounds.width(), bounds.height()) * 0.5);
    if (bounds.width() > 4 && bounds.height() > 4) {
        p.setPen(QPen(lightGlass ? QColor(255, 255, 255, 170) : QColor(255, 255, 255, 36), 1.0));
        p.drawPath(GlassFinish::squirclePath(bounds.adjusted(1., 1., -1., -1.), qMax<qreal>(0., radius - 1.)));
    }
    // The chevron turns with the drawer: down when shut, up when open.
    paintFold(p, QPointF(w-kFoldInset,TITLE_H/2.+(m_liquidGlassEnabled ? 5*t : 0)),
              readableInk(m_hasTitleFont ? m_titleFontColor : QColor(Qt::white)), t, false);
    p.restore();
}

void FenceWidget::paintEvent(QPaintEvent *event)
{
    QPainter p(this);
    p.setClipRegion(event->region());
    p.setRenderHint(QPainter::Antialiasing);

    if (!m_collapseSnapshot.isNull()) {
        paintCollapseDrawer(p);
        return;
    }
    const QRectF r(rect());

    // 整体背景
    bool glass = m_liquidGlassEnabled;
    if (glass) {
        prepareGlassCache();
        glass = !m_glassImage.isNull();
    }
    const QPainterPath bgPath = fenceShapePath(glass);
    if (glass) {
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(QRectF(rect()), m_glassImage);
        if (m_glassHover > 0) {
            p.save();
            p.setClipPath(bgPath, Qt::IntersectClip);
            QRadialGradient light(m_glassPointer, 110);
            light.setColorAt(0, QColor(230, 248, 255, qRound(210*m_glassHover)));
            light.setColorAt(0.42, QColor(196, 228, 255, qRound(70*m_glassHover)));
            light.setColorAt(1, Qt::transparent);
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QBrush(light), 1.6));
            p.drawPath(bgPath);
            light.setColorAt(0, QColor(202, 231, 255, qRound(28*m_glassHover)));
            light.setColorAt(0.42, QColor(196, 228, 255, qRound(10*m_glassHover)));
            p.setPen(QPen(QBrush(light), 7));
            p.drawPath(bgPath);
            p.restore();
        }
    } else {
        p.fillPath(bgPath, m_color);
    }

    // 标题栏（略深，与主体平滑衔接）
    QColor titleBg = m_color;
    titleBg.setAlpha(qMin(255, m_color.alpha() + 60));
    QPainterPath titlePath;
    titlePath.addRoundedRect(QRectF(0, 0, width(), TITLE_H), 10, 10);
    QPainterPath cut;
    cut.addRect(QRectF(0, TITLE_H / 2.0, width(), TITLE_H / 2.0));
    titlePath = titlePath.united(cut).intersected(bgPath);
    if (!glass) p.fillPath(titlePath, titleBg);

    // 边框
    if (m_editMode)
        p.setPen(QPen(QColor(255, 200, 0, 230), 2));
    else {
        QColor border = m_hasTitleFont ? m_titleFontColor : QColor(Qt::white);
        border.setAlpha(55);
        p.setPen(QPen(border, 1));
    }
    if (!glass || m_editMode) p.drawPath(bgPath);

    // Keep the personal badge and typeface, with a small status dot only
    // when the user has cleared the badge. Count follows the actual text.
    const bool lightGlass = glass && LquiEffects::lightGlass();
    int titleX = qMax(glass ? 18 : 14, magneticContentInset());
    const QColor ink = readableInk(m_hasTitleFont ? m_titleFontColor : QColor(Qt::white));
    const int centerY = TITLE_H/2 + (glass && !m_collapsed ? 5 : 0);
    if (hasTitleIcon()) {
        const int side = 18;
        p.drawPixmap(titleX, centerY-side/2,
                     titleBadge(m_titleIcon, m_titleIconThemeName, side, devicePixelRatioF()));
        titleX += side + 7;
    } else {
        p.setPen(Qt::NoPen);
        p.setBrush(lightGlass ? QColor(15, 118, 110) : (glass ? QColor(132,232,215) : ink));
        p.drawEllipse(QPointF(titleX+9,centerY),3.5,3.5);
        titleX += 25;
    }
    QFont titleFont = font();
    if (m_hasTitleFont && !m_titleFontFamily.isEmpty()) titleFont.setFamily(m_titleFontFamily);
    titleFont.setPixelSize(m_hasTitleFont ? m_titleFontSize : 14);
    titleFont.setWeight(m_hasTitleFont ? (m_titleFontBold ? QFont::Bold : QFont::Normal) : QFont::DemiBold);
    titleFont.setItalic(m_hasTitleFont && m_titleFontItalic);
    QFont countFont = font();
    countFont.setPixelSize(12);
    countFont.setWeight(QFont::Normal);
    const QFontMetrics titleMetrics(titleFont), countMetrics(countFont);
    const int available = qMax(0, width()-kFoldHitWidth-titleX-4);
    const QString count = QString::number(m_icons.size());
    const int countWidth = countMetrics.horizontalAdvance(count)+2;
    const bool showCount = !m_embeddedWidget && available >= countWidth+8+titleMetrics.horizontalAdvance(QStringLiteral("…"));
    const int textWidth = available - (showCount ? countWidth+8 : 0);
    const QString caption = titleMetrics.elidedText(m_title,Qt::ElideRight,textWidth);
    const QRect titleRect(titleX,centerY-TITLE_H/2,textWidth,TITLE_H);
    p.setFont(titleFont);
    const auto flags=Qt::AlignVCenter|Qt::AlignLeft|Qt::TextSingleLine;
    if (glass && ink.lightness()>160) {
        p.setPen(QColor(0,12,30,90));
        p.drawText(titleRect.translated(0,1),flags,caption);
    }
    p.setPen(ink);
    p.drawText(titleRect,flags,caption);
    if (showCount) {
        const int x=titleX+qMin(textWidth,titleMetrics.horizontalAdvance(caption))+8;
        QColor secondary=ink;
        secondary.setAlphaF(ink.alphaF()*(lightGlass ? .84 : .74));
        p.setPen(secondary);
        p.setFont(countFont);
        p.drawText(QRect(x,centerY-TITLE_H/2,countWidth,TITLE_H),flags,count);
    }
    if (!m_hideCollapseArrow) {
        const auto center=QPointF(width()-kFoldInset,centerY);
        const bool hot=glass && m_glassHover>.25 && m_glassPointer.y()<TITLE_H
            && m_glassPointer.x()>width()-kFoldHitWidth;
        paintFold(p,center,ink,m_collapsed ? 0. : 1.,hot);
    }

    const int viewportH = contentViewportHeight();
    if (!m_collapsed && m_contentHeight > viewportH && viewportH > 0) {
        const int trackH = viewportH;
        const int thumbH = qMax(24, trackH * viewportH / qMax(viewportH, m_contentHeight));
        const int maxOffset = qMax(1, m_contentHeight - viewportH);
        const int thumbY = contentTop()
            + (trackH - thumbH) * m_scrollOffset / maxOffset;
        p.setPen(Qt::NoPen);
        p.setBrush(lightGlass ? QColor(20, 38, 58, 72) : QColor(255, 255, 255, 80));
        p.drawRoundedRect(width() - 8, thumbY, 4, thumbH, 2, 2);
    }

    // ── 编辑模式：底部提示 + 8个控制手柄 ───────────────────
    if (m_editMode) {
        QFont fHint;
        fHint.setPixelSize(10);
        p.setFont(fHint);
        p.setPen(QColor(255, 200, 0, 220));
        p.drawText(rect().adjusted(6, 0, -6, -4),
                   Qt::AlignBottom | Qt::AlignLeft,
                   "✎ 编辑模式  拖动移位 / 边缘缩放");
        drawHandles(p);
    }

    // 吸附辅助线（画在最上层）
    if (!m_snapGuides.isEmpty())
        drawSnapGuides(p);
}

// ── 边缘检测 ─────────────────────────────────────────────

FenceWidget::Edge FenceWidget::hitEdge(const QPoint &pt) const
{
    if (!m_editMode) return None;
    const bool l = pt.x() < EDGE_W;
    const bool r = pt.x() > width()  - EDGE_W;
    if (m_collapsed) return l ? EL : r ? ER : None;
    const bool t = pt.y() < EDGE_W;
    const bool b = pt.y() > height() - EDGE_W;
    if (t && l) return ETL;
    if (t && r) return ETR;
    if (b && l) return EBL;
    if (b && r) return EBR;
    if (l) return EL;
    if (r) return ER;
    if (t) return ET;
    if (b) return EB;
    return None;
}

void FenceWidget::applyCursor(Edge e)
{
    switch (e) {
    case ETL: case EBR: setCursor(Qt::SizeFDiagCursor); break;
    case ETR: case EBL: setCursor(Qt::SizeBDiagCursor); break;
    case EL:  case ER:  setCursor(Qt::SizeHorCursor);   break;
    case ET:  case EB:  setCursor(Qt::SizeVerCursor);   break;
    default:
        setCursor(m_editMode
                  ? Qt::SizeAllCursor
                  : Qt::ArrowCursor);
    }
}

// ── 鼠标事件 ─────────────────────────────────────────────

void FenceWidget::mousePressEvent(QMouseEvent *e)
{
    if (!m_editMode && m_viewMode == ViewMode::Columns && m_columnScroll->isVisible()
        && m_iconViewport->geometry().contains(e->pos()) && hitEdge(e->pos()) == None
        && (e->button() == Qt::LeftButton || e->button() == Qt::MiddleButton)) {
        setFocus(Qt::MouseFocusReason);
        emit interactionStarted(this);
        if (e->button() == Qt::LeftButton && !(e->modifiers() & Qt::ControlModifier)) clearIconSelection();
        m_columnPanStart = m_columnScroll->value();
        m_mouseStart = e->globalPos();
        grabMouse(Qt::ClosedHandCursor);
        e->accept();
        return;
    }
    if (e->button() != Qt::LeftButton) { e->ignore(); return; }

    setFocus(Qt::MouseFocusReason);
    emit interactionStarted(this);

    // The fold target stays clickable in layout editing mode.
    if (e->pos().y() < TITLE_H && e->pos().x() > width() - kFoldHitWidth &&
        !(m_editMode && hitEdge(e->pos()) != None)) {
        setCollapsed(!m_collapsed);
        e->accept();
        return;
    }

    // ── 单击标题栏其他区域：折叠/展开 ──
    if (e->pos().y() < TITLE_H && !m_editMode) {
        setCollapsed(!m_collapsed);
        e->accept();
        return;
    }

    if (!m_editMode && !(e->modifiers() & Qt::ControlModifier))
        clearIconSelection();

    if (m_editMode && m_collapseAnimation &&
        m_collapseAnimation->state() == QAbstractAnimation::Running) {
        m_collapseAnimation->stop();
        m_collapseSnapshot = {};
        m_collapseContent = {};
        resize(width(), m_collapsed ? TITLE_H : m_expandedH);
        layoutIcons();
    }
    m_mouseStart = e->globalPos();
    m_geoStart   = geometry();
    m_resizeEdge = hitEdge(e->pos());

    // 编辑模式下标题栏主体区域优先用于移动，只有左右边缘/角点才用于缩放。
    // 这样不会因为点到标题栏上沿而误触发纵向缩放，导致看起来“拖不动”。
    if (m_editMode && e->pos().y() < TITLE_H &&
        e->pos().x() >= EDGE_W && e->pos().x() <= width() - EDGE_W) {
        m_resizeEdge = None;
    }

    if (m_resizeEdge != None) {
        m_resizing = true;
        m_dragging = false;
    } else if (m_editMode) {
        m_dragging = true;
        m_resizing = false;
        grabMouse();
    }
    raise();
    e->accept();
}

void FenceWidget::mouseMoveEvent(QMouseEvent *e)
{
    if (m_columnPanStart >= 0) {
        m_columnScroll->setValue(m_columnPanStart + m_mouseStart.x() - e->globalX());
        e->accept();
        return;
    }
    if (!m_dragging && !m_resizing) {
        applyCursor(hitEdge(e->pos()));
        return;
    }

    const QPoint delta = e->globalPos() - m_mouseStart;
    QRect geo = m_geoStart;

    if (m_dragging) {
        geo.moveTo(geo.topLeft() + delta);
        geo = computeSnappedGeometry(geo);
        geo = applyWallpaperMagnet(geo);
        move(geo.topLeft());
        if (size() != geo.size())
            resize(geo.size());
    } else {
        if (m_resizeEdge & EL) geo.setLeft(geo.left()     + delta.x());
        if (m_resizeEdge & ER) geo.setRight(geo.right()   + delta.x());
        if (m_resizeEdge & ET) geo.setTop(geo.top()       + delta.y());
        if (m_resizeEdge & EB) geo.setBottom(geo.bottom() + delta.y());
        geo.setWidth(qMax(geo.width(),   160));
        geo.setHeight(m_collapsed ? TITLE_H : qMax(geo.height(), TITLE_H + 60));
        geo = computeSnappedGeometry(geo);
        geo = applyWallpaperMagnet(geo);
        if (m_collapsed) geo.setHeight(TITLE_H);
        setGeometry(geo);
    }
    update();
    e->accept();
}

void FenceWidget::mouseReleaseEvent(QMouseEvent *e)
{
    e->accept();
    cancelPointerInteraction();
}

void FenceWidget::mouseDoubleClickEvent(QMouseEvent *e)
{
    // 双击标题栏仅用于重命名（编辑模式）
    if (e->pos().y() < TITLE_H) {
        if (m_editMode)
            showRenameDialog();
    }
    e->accept();
}

void FenceWidget::showRenameDialog()
{
    bool ok = false;
    const QString t = LiquidDialog::getText(
        this, "重命名分区", "分区名称：",
        QLineEdit::Normal, m_title, &ok);
    if (ok && !t.isEmpty()) setTitle(t);
}

void FenceWidget::setSortMode(SortMode mode)
{
    // The existing date shortcut starts with the most recently modified file.
    const auto order = m_sortMode == SortMode::Manual && mode == SortMode::ModifiedTime
        ? Qt::DescendingOrder : m_sortOrder;
    setSortOptions(mode, order, m_foldersFirst);
}

void FenceWidget::setSortOptions(SortMode mode, Qt::SortOrder order, bool foldersFirst)
{
    if (mode == m_sortMode && order == m_sortOrder && foldersFirst == m_foldersFirst) return;
    clearReorderPreview(false);
    m_sortMode = mode;
    m_sortOrder = order;
    m_foldersFirst = foldersFirst;
    applySort();
    layoutIcons();
    emit sortOptionsChanged();
}

void FenceWidget::applySort()
{
    if (m_sortMode == SortMode::Manual) {
        if (m_foldersFirst)
            std::stable_partition(m_icons.begin(), m_icons.end(), [](DesktopIcon *icon) { return icon->item().isDir; });
        return;
    }
    QHash<DesktopIcon *, QDateTime> modified;
    if (m_sortMode == SortMode::ModifiedTime)
        for (auto *icon : m_icons)
            modified.insert(icon, QFileInfo(icon->item().filePath).lastModified());
    std::stable_sort(m_icons.begin(), m_icons.end(), [this,&modified](DesktopIcon *a, DesktopIcon *b) {
        const auto &lhs = a->item();
        const auto &rhs = b->item();
        if (m_foldersFirst && lhs.isDir != rhs.isDir) return lhs.isDir;
        int cmp = 0;
        if (m_sortMode == SortMode::Type) cmp = lhs.mimeType.compare(rhs.mimeType);
        if (m_sortMode == SortMode::ModifiedTime) {
            const auto at = modified.value(a), bt = modified.value(b);
            cmp = at < bt ? -1 : at > bt ? 1 : 0;
        }
        if (cmp == 0) cmp = lhs.displayName.localeAwareCompare(rhs.displayName);
        if (cmp == 0) cmp = lhs.filePath.compare(rhs.filePath);
        return m_sortOrder == Qt::AscendingOrder ? cmp < 0 : cmp > 0;
    });
}

void FenceWidget::addArrangementMenus(QMenu &menu)
{
    if (m_embeddedWidget) return;
    auto *sort = menu.addMenu("排序");
    MenuStyle::applyVenturaContextMenu(sort);
    auto *keys = new QActionGroup(sort);
    const auto key = [&](const QString &label, SortMode mode) {
        auto *a = sort->addAction(label);
        keys->addAction(a); a->setCheckable(true); a->setChecked(m_sortMode == mode);
        connect(a, &QAction::triggered, this, [this,mode] { setSortMode(mode); });
    };
    key("手动排列", SortMode::Manual); key("按名称", SortMode::Name);
    key("按类型", SortMode::Type); key("按修改时间", SortMode::ModifiedTime);
    sort->addSeparator();
    auto *directions = new QActionGroup(sort);
    for (auto order : {Qt::AscendingOrder,Qt::DescendingOrder}) {
        auto *a = sort->addAction(order == Qt::AscendingOrder ? "升序" : "降序");
        directions->addAction(a);a->setCheckable(true);a->setChecked(m_sortMode != SortMode::Manual && m_sortOrder == order);
        connect(a,&QAction::triggered,this,[this,order] {
            setSortOptions(m_sortMode == SortMode::Manual ? SortMode::Name : m_sortMode,order,m_foldersFirst);
        });
    }
    sort->addSeparator();
    auto *folders = sort->addAction("文件夹在前");
    folders->setCheckable(true);folders->setChecked(m_foldersFirst);
    connect(folders,&QAction::triggered,this,[this](bool on) { setSortOptions(m_sortMode,m_sortOrder,on); });

    auto *view = menu.addMenu("视图");
    MenuStyle::applyVenturaContextMenu(view);
    auto *modes = new QActionGroup(view);
    for (auto mode : {ViewMode::Grid,ViewMode::List,ViewMode::Columns}) {
        auto *action = view->addAction(mode == ViewMode::Grid ? "网格视图" : mode == ViewMode::List ? "纵向列表" : "横向分栏");
        modes->addAction(action);action->setCheckable(true);action->setChecked(mode == m_viewMode);
        connect(action,&QAction::triggered,this,[this,mode] { setViewMode(mode); });
    }
}

void FenceWidget::keyPressEvent(QKeyEvent *e)
{
    // Shift+Delete is also a Qt standard Cut binding; handle it first.
    if (e->key() == Qt::Key_Delete && e->modifiers() == Qt::ShiftModifier) {
        if (!e->isAutoRepeat()) deleteSelectedIconsPermanently();
        e->accept();
        return;
    }

    if (e->matches(QKeySequence::SelectAll)) {
        emit interactionStarted(this);
        selectAllIcons();
        e->accept();
        return;
    }
    if (e->matches(QKeySequence::Undo)) {
        emit undoRequested();
        e->accept();
        return;
    }
    if (e->matches(QKeySequence::Copy)) {
        copySelectedIcons(false);
        e->accept();
        return;
    }
    if (e->matches(QKeySequence::Cut)) {
        copySelectedIcons(true);
        e->accept();
        return;
    }
    if (e->matches(QKeySequence::Paste)) {
        pasteClipboardFiles();
        e->accept();
        return;
    }

    switch (e->key()) {
    case Qt::Key_Delete:
        trashSelectedIcons();
        e->accept();
        return;
    case Qt::Key_F2:
        renameFirstSelectedIcon();
        e->accept();
        return;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        openSelectedIcons();
        e->accept();
        return;
    case Qt::Key_Escape:
        clearIconSelection();
        e->accept();
        return;
    default:
        QWidget::keyPressEvent(e);
    }
}

// ── 右键菜单 ─────────────────────────────────────────────

void FenceWidget::contextMenuEvent(QContextMenuEvent *e)
{
    setFocus(Qt::MouseFocusReason);
    emit interactionStarted(this);

    if (e->pos().y() > TITLE_H) {
        QMenu menu(this);
        MenuStyle::applyVenturaContextMenu(&menu);

        auto *actUndo = menu.addAction(
            QIcon::fromTheme("edit-undo"), "撤回");
        actUndo->setShortcut(QKeySequence::Undo);
        connect(actUndo, &QAction::triggered,
                this, [this] { emit undoRequested(); });

        menu.addSeparator();

        auto *actPaste = menu.addAction(
            QIcon::fromTheme("edit-paste"), "粘贴");
        actPaste->setEnabled(!m_locked && FileClipboard::hasFiles());
        connect(actPaste, &QAction::triggered,
                [this] { pasteClipboardFiles(); });

        QMenu *newMenu = menu.addMenu(
            QIcon::fromTheme("document-new"), "新建");
        MenuStyle::applyVenturaContextMenu(newMenu);
        newMenu->setEnabled(!m_locked);

        auto *actNewDir = newMenu->addAction(
            QIcon::fromTheme("folder-new"), "文件夹");
        connect(actNewDir, &QAction::triggered,
                this, &FenceWidget::createNewDirectory);

        newMenu->addSeparator();
        auto addNewFile = [this, newMenu](const QString &label,
                                           const QString &baseName,
                                           const QString &suffix,
                                           const QString &iconName) {
            QAction *action = newMenu->addAction(
                QIcon::fromTheme(iconName), label);
            connect(action, &QAction::triggered,
                    [this, baseName, suffix] {
                createNewFile(baseName, suffix);
            });
        };
        addNewFile("文本文档 (.txt)", "新建文本文档", ".txt",
                   "text-x-generic");
        addNewFile("Word 文档 (.docx)", "新建 Word 文档", ".docx",
                   "x-office-document");
        addNewFile("Excel 工作表 (.xlsx)", "新建 Excel 工作表", ".xlsx",
                   "x-office-spreadsheet");
        addNewFile("PowerPoint 演示文稿 (.pptx)",
                   "新建 PowerPoint 演示文稿", ".pptx",
                   "x-office-presentation");
        addNewFile("Markdown 文档 (.md)", "新建 Markdown 文档", ".md",
                   "text-markdown");
        addNewFile("CSV 表格 (.csv)", "新建 CSV 表格", ".csv",
                   "text-csv");
        addNewFile("JSON 文件 (.json)", "新建 JSON 文件", ".json",
                   "application-json");

        menu.addSeparator();

        auto *actSelectAll = menu.addAction("全选");
        actSelectAll->setEnabled(!m_icons.isEmpty());
        connect(actSelectAll, &QAction::triggered,
                [this] { selectAllIcons(); });

        const bool hasSelection = !selectedFilePaths().isEmpty();
        auto *actCopy = menu.addAction(
            QIcon::fromTheme("edit-copy"), "复制");
        actCopy->setEnabled(hasSelection);
        connect(actCopy, &QAction::triggered,
                [this] { copySelectedIcons(false); });

        auto *actCut = menu.addAction(
            QIcon::fromTheme("edit-cut"), "剪切");
        actCut->setEnabled(hasSelection);
        connect(actCut, &QAction::triggered,
                [this] { copySelectedIcons(true); });

        menu.addSeparator();
        addArrangementMenus(menu);
        auto *actSettings = menu.addAction("分区设置…");
        actSettings->setObjectName("fenceSettingsAction");
        connect(actSettings, &QAction::triggered, this, [this] {
            if (auto *canvas = qobject_cast<DesktopCanvas *>(parentWidget()))
                canvas->showSettingsPage("fence:" + fenceId());
        });

        menu.exec(e->globalPos());
        e->accept();
        return;
    }

    QMenu menu(this);
    MenuStyle::applyVenturaContextMenu(&menu);

    auto *actUndo = menu.addAction(
        QIcon::fromTheme("edit-undo"), "撤回");
    actUndo->setShortcut(QKeySequence::Undo);
    connect(actUndo, &QAction::triggered,
            this, [this] { emit undoRequested(); });

    menu.addSeparator();

    auto *actRename = menu.addAction("重命名");
    actRename->setEnabled(!m_locked);
    connect(actRename, &QAction::triggered,
            [this] { showRenameDialog(); });

    auto *actCollapse = menu.addAction(m_collapsed ? "展开" : "折叠");
    connect(actCollapse, &QAction::triggered,
            [this] { setCollapsed(!m_collapsed); });

    auto *actLock = menu.addAction(m_locked ? "解锁分区" : "锁定分区");
    connect(actLock, &QAction::triggered, [this] {
        setLocked(!m_locked);
        emit geometryChanged();
    });

    menu.addSeparator();

    addArrangementMenus(menu);

    menu.addSeparator();
    auto *actSettings = menu.addAction("分区设置…");
    actSettings->setObjectName("fenceSettingsAction");
    connect(actSettings, &QAction::triggered, this, [this] {
        if (auto *canvas = qobject_cast<DesktopCanvas *>(parentWidget()))
            canvas->showSettingsPage("fence:" + fenceId());
    });

    menu.addSeparator();

    auto *actDel = menu.addAction("删除此分区");
    actDel->setEnabled(!m_locked);
    connect(actDel, &QAction::triggered, [this] {
        if (LiquidDialog::question(this, "确认",
                QString("删除分区 \"%1\"？\n"
                        "内部文件图标将回到桌面。").arg(m_title))
            == QMessageBox::Yes)
            emit deleteRequested(this);
    });

    menu.exec(e->globalPos());
    e->accept();
}

// ── 拖放 ─────────────────────────────────────────────────

void FenceWidget::dragEnterEvent(QDragEnterEvent *e)
{
    if(acceptsIconReorder(e->mimeData(),e->source())) {
        previewIconReorder(e->mimeData(),e->pos());e->setDropAction(Qt::MoveAction);e->accept();return;
    }
    clearReorderPreview(true);
    if (e->mimeData()->hasUrls() ||
        e->mimeData()->hasFormat("application/x-kyfences-sysicon")) {
        if (e->mimeData()->hasFormat(kInternalFileDragMime))
            e->setDropAction(Qt::MoveAction);
        e->accept();
    }
}

void FenceWidget::dragMoveEvent(QDragMoveEvent *e)
{
    if(acceptsIconReorder(e->mimeData(),e->source())) {
        previewIconReorder(e->mimeData(),e->pos());e->setDropAction(Qt::MoveAction);e->accept();return;
    }
    clearReorderPreview(true);
    if (e->mimeData()->hasUrls() ||
        e->mimeData()->hasFormat("application/x-kyfences-sysicon")) {
        if (e->mimeData()->hasFormat(kInternalFileDragMime))
            e->setDropAction(Qt::MoveAction);
        e->accept();
    }
}

void FenceWidget::dropEvent(QDropEvent *e)
{
    if(acceptsIconReorder(e->mimeData(),e->source())) {
        commitIconReorder(e->mimeData(),e->pos());e->setDropAction(Qt::MoveAction);e->accept();return;
    }
    clearReorderPreview(false);
    if (e->mimeData()->hasFormat("application/x-kyfences-sysicon")) {
        const QString path = QString::fromUtf8(
            e->mimeData()->data("application/x-kyfences-sysicon")).trimmed();
        DesktopItem item = DesktopItem::fromStoredPath(path);
        if (item.isValid()) {
            if (auto *sourceIcon = qobject_cast<DesktopIcon *>(e->source())) {
                if (iconBelongsToThisFence(sourceIcon)) {
                    moveItemsToIndex(QStringList() << path,
                                     dropInsertionIndex(e->pos()));
                    e->setDropAction(Qt::MoveAction);
                    e->accept();
                    return;
                }
            }

            insertItem(item, dropInsertionIndex(e->pos()));
            emit fileDropped(item.filePath);
            e->acceptProposedAction();
            return;
        }
        e->ignore();
        return;
    }

    QStringList paths;
    for (const QUrl &url : e->mimeData()->urls()) {
        const QString path = url.toLocalFile();
        if (!path.isEmpty() && !paths.contains(path))
            paths << path;
    }

    if (paths.isEmpty()) {
        e->ignore();
        return;
    }

    if (auto *sourceIcon = qobject_cast<DesktopIcon *>(e->source())) {
        if (iconBelongsToThisFence(sourceIcon)) {
            moveItemsToIndex(paths, dropInsertionIndex(e->pos()));
            e->setDropAction(Qt::MoveAction);
            e->accept();
            return;
        }
    }

    const bool internal =
        e->mimeData()->hasFormat(kInternalFileDragMime);
    Qt::DropAction action = e->dropAction();
    if (action == Qt::IgnoreAction)
        action = e->proposedAction();
    if (action == Qt::IgnoreAction)
        action = Qt::CopyAction;
    const int insertAt = dropInsertionIndex(e->pos());
    auto place = [this, insertAt](const FileClipboard::PasteResult &result) {
        int at = insertAt;
        for (const auto &path : result.placedPaths) {
            const DesktopItem item = DesktopItem::fromStoredPath(path);
            if (!item.isValid()) continue;
            insertItem(item, at++); emit fileDropped(item.filePath);
        }
        if (!result.transferredPaths.isEmpty())
            emit filesPasted(result.placedSourcePaths, result.transferredPaths, result.move);
        if (!result.failedPaths.isEmpty())
            LiquidDialog::warning(this, "拖放未完成", QString("有 %1 个项目失败或已取消。").arg(result.failedPaths.size()));
    };
    bool accepted = true;
    if (internal) {
        FileClipboard::PasteResult result; result.placedPaths = paths;
        place(result);
    } else {
        accepted = FileClipboard::transferFilesAsync(paths, primaryDesktopDirectory(),
            action == Qt::MoveAction, true, this, place);
    }
    e->setDropAction(internal ? Qt::MoveAction : action);
    if (accepted) e->accept(); else e->ignore();
}

// ── 分区字体设置对话框 ─────────────────────────────────

void FenceWidget::showFontSettingsDialog()
{
    if (auto *canvas=qobject_cast<DesktopCanvas *>(parentWidget()))
        canvas->showSettingsPage("fence:"+fenceId());
}

QWidget *FenceWidget::createFontSettingsPage(QWidget *parent)
{
    auto *form=new QWidget(parent); QWidget &dlg=*form;
    connect(this,&QObject::destroyed,form,&QObject::deleteLater);
    dlg.setWindowTitle(QString("分区「%1」内部图标字体设置").arg(m_title));
    dlg.setMinimumWidth(340);

    auto *layout = new QFormLayout(&dlg);

    // 字体族
    auto *fontCombo = new QComboBox(&dlg);
    static const QStringList families = QFontDatabase().families();
    fontCombo->addItem("系统默认", QString());
    for (const QString &f : families)
        fontCombo->addItem(f, f);
    const QString effectiveFontFamily = m_hasLocalFont
        ? m_localFontFamily : m_inheritedIconFontFamily;
    if (!effectiveFontFamily.isEmpty()) {
        int idx = fontCombo->findData(effectiveFontFamily);
        if (idx < 0) {
            fontCombo->addItem(effectiveFontFamily, effectiveFontFamily);
            idx = fontCombo->count() - 1;
        }
        if (idx >= 0) fontCombo->setCurrentIndex(idx);
    }
    layout->addRow("内部字体：", fontCombo);

    // 字号
    auto *sizeSpin = new QSpinBox(&dlg);
    sizeSpin->setRange(8, 24);
    sizeSpin->setValue(m_hasLocalFont ? m_localFontSize : m_inheritedIconFontSize);
    sizeSpin->setSuffix(" px");
    layout->addRow("内部字号：", sizeSpin);

    // 粗体
    auto *boldCheck = new QCheckBox("粗体", &dlg);
    boldCheck->setChecked(m_hasLocalFont ? m_localFontBold : m_inheritedIconFontBold);
    layout->addRow("", boldCheck);

    // 斜体
    auto *italicCheck = new QCheckBox("斜体", &dlg);
    italicCheck->setChecked(m_hasLocalFont ? m_localFontItalic : m_inheritedIconFontItalic);
    layout->addRow("", italicCheck);

    // 字体颜色
    auto chosenColor = std::make_shared<QColor>(m_hasLocalFont
        ? m_localFontColor : m_inheritedIconFontColor);
    auto *colorBtn = new QPushButton(&dlg);
    auto updateColorBtn = [colorBtn, chosenColor] {
        QPixmap px(48, 16);
        px.fill(*chosenColor);
        colorBtn->setIcon(QIcon(px));
        colorBtn->setText(chosenColor->name());
    };
    updateColorBtn();
    connect(colorBtn, &QPushButton::clicked, &dlg, [=, &dlg] {
        QColor c = LiquidDialog::getColor(*chosenColor, &dlg, "选择字体颜色");
        if (c.isValid()) {
            *chosenColor = c;
            updateColorBtn();
        }
    });
    layout->addRow("内部字体颜色：", colorBtn);

    // 重置按钮（恢复为全局设置）
    auto *resetBtn = new QPushButton("内部图标恢复为全局设置", &dlg);
    resetBtn->setProperty("settingsImmediate",true);
    layout->addRow("", resetBtn);

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Apply, &dlg);
    layout->addRow(buttons);

    connect(resetBtn,&QPushButton::clicked,&dlg,[=, &dlg] {

            // 清除本地字体设置
            m_hasLocalFont = false;
            for (auto *icon : m_icons)
                applyInheritedIconFont(icon);
            const QSignalBlocker b1(fontCombo), b2(sizeSpin), b3(boldCheck), b4(italicCheck);
            int inheritedFontIndex = fontCombo->findData(m_inheritedIconFontFamily);
            if (!m_inheritedIconFontFamily.isEmpty() && inheritedFontIndex < 0) {
                fontCombo->addItem(m_inheritedIconFontFamily, m_inheritedIconFontFamily);
                inheritedFontIndex = fontCombo->count() - 1;
            }
            fontCombo->setCurrentIndex(inheritedFontIndex >= 0 ? inheritedFontIndex : 0);
            sizeSpin->setValue(m_inheritedIconFontSize);
            boldCheck->setChecked(m_inheritedIconFontBold);
            italicCheck->setChecked(m_inheritedIconFontItalic);
            *chosenColor = m_inheritedIconFontColor;
            updateColorBtn();
            update();
            emit geometryChanged();
            dlg.setProperty("settingsDirty",false);
    });
    connect(buttons->button(QDialogButtonBox::Apply),&QPushButton::clicked,&dlg,[=, &dlg] {

        const QString family = fontCombo->currentData().toString();
        const bool bold = boldCheck->isChecked();
        const bool italic = italicCheck->isChecked();
        if (!m_hasLocalFont && family == m_inheritedIconFontFamily
            && sizeSpin->value() == m_inheritedIconFontSize
            && *chosenColor == m_inheritedIconFontColor
            && bold == m_inheritedIconFontBold
            && italic == m_inheritedIconFontItalic) {
            dlg.setProperty("settingsDirty",false);
            return;
        }
        m_hasLocalFont = true;
        m_localFontFamily = family;
        m_localFontSize = sizeSpin->value();
        m_localFontColor = *chosenColor;
        m_localFontBold = bold;
        m_localFontItalic = italic;

        // 应用到所有图标
        for (auto *icon : m_icons)
            applyLocalIconFont(icon);
        emit geometryChanged();
        dlg.setProperty("settingsDirty",false);
    });
    return form;
}

void FenceWidget::showTitleFontSettingsDialog()
{
    if (auto *canvas=qobject_cast<DesktopCanvas *>(parentWidget()))
        canvas->showSettingsPage("fence:"+fenceId());
}

QWidget *FenceWidget::createTitleFontSettingsPage(QWidget *parent)
{
    auto *form=new QWidget(parent); QWidget &dlg=*form;
    connect(this,&QObject::destroyed,form,&QObject::deleteLater);
    dlg.setWindowTitle(QString("分区「%1」标题字体设置").arg(m_title));
    dlg.setMinimumWidth(340);

    auto *layout = new QFormLayout(&dlg);

    auto *fontCombo = new QComboBox(&dlg);
    static const QStringList families = QFontDatabase().families();
    fontCombo->addItem("系统默认", QString());
    for (const QString &f : families)
        fontCombo->addItem(f, f);
    if (m_hasTitleFont && !m_titleFontFamily.isEmpty()) {
        int idx = fontCombo->findData(m_titleFontFamily);
        if (idx < 0) {
            fontCombo->addItem(m_titleFontFamily, m_titleFontFamily);
            idx = fontCombo->count() - 1;
        }
        if (idx >= 0) fontCombo->setCurrentIndex(idx);
    }
    layout->addRow("标题字体：", fontCombo);

    auto *sizeSpin = new QSpinBox(&dlg);
    sizeSpin->setRange(9, 28);
    sizeSpin->setValue(m_hasTitleFont ? m_titleFontSize : 13);
    sizeSpin->setSuffix(" px");
    layout->addRow("标题字号：", sizeSpin);

    auto *boldCheck = new QCheckBox("粗体", &dlg);
    boldCheck->setChecked(m_hasTitleFont ? m_titleFontBold : true);
    layout->addRow("", boldCheck);

    auto *italicCheck = new QCheckBox("斜体", &dlg);
    italicCheck->setChecked(m_hasTitleFont ? m_titleFontItalic : false);
    layout->addRow("", italicCheck);

    auto chosenColor = std::make_shared<QColor>(m_hasTitleFont ? m_titleFontColor : Qt::white);
    auto *colorBtn = new QPushButton(&dlg);
    auto updateColorBtn = [colorBtn, chosenColor] {
        QPixmap px(48, 16);
        px.fill(*chosenColor);
        colorBtn->setIcon(QIcon(px));
        colorBtn->setText(chosenColor->name());
    };
    updateColorBtn();
    connect(colorBtn, &QPushButton::clicked, &dlg, [=, &dlg] {
        QColor c = LiquidDialog::getColor(*chosenColor, &dlg, "选择标题字体颜色");
        if (c.isValid()) {
            *chosenColor = c;
            updateColorBtn();
        }
    });
    layout->addRow("标题字体颜色：", colorBtn);

    auto *resetBtn = new QPushButton("标题恢复为默认设置", &dlg);
    resetBtn->setProperty("settingsImmediate",true);
    layout->addRow("", resetBtn);

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Apply, &dlg);
    layout->addRow(buttons);

    connect(resetBtn,&QPushButton::clicked,&dlg,[=, &dlg] {

            m_hasTitleFont = false;
            const QSignalBlocker b1(fontCombo), b2(sizeSpin), b3(boldCheck), b4(italicCheck);
            fontCombo->setCurrentIndex(0);
            sizeSpin->setValue(13);
            boldCheck->setChecked(true);
            italicCheck->setChecked(false);
            *chosenColor = Qt::white;
            updateColorBtn();
            update();
            emit geometryChanged();
            dlg.setProperty("settingsDirty",false);
    });
    connect(buttons->button(QDialogButtonBox::Apply),&QPushButton::clicked,&dlg,[=, &dlg] {

        const QString family = fontCombo->currentData().toString();
        const int size = sizeSpin->value();
        const bool bold = boldCheck->isChecked();
        const bool italic = italicCheck->isChecked();
        if (!m_hasTitleFont && family.isEmpty() && size == 13
            && *chosenColor == QColor(Qt::white) && bold && !italic) {
            dlg.setProperty("settingsDirty",false);
            return;
        }
        m_hasTitleFont = true;
        m_titleFontFamily = family;
        m_titleFontSize = size;
        m_titleFontColor = *chosenColor;
        m_titleFontBold = bold;
        m_titleFontItalic = italic;
        update();
        emit geometryChanged();
        dlg.setProperty("settingsDirty",false);
    });
    return form;
}
