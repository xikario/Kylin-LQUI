#include "DockWindow.h"
#include "GlassCorners.h"
#include "LayoutDiscard.h"
#include "ReadableIcon.h"
#include "TaskMerge.h"
#include <QHBoxLayout>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QGuiApplication>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QMenu>
#include <QShowEvent>
#include <QResizeEvent>
#include <QProcess>
#include <QFileInfo>
#include <QElapsedTimer>
#include <cstdio>

DockWindow::DockWindow()
    : strut_(this)
{
    setObjectName(QStringLiteral("kylinLiquidDock"));
    setWindowTitle(QStringLiteral("kylin-liquid-dock"));
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus | Qt::WindowStaysOnTopHint | Qt::Tool);
    setAttribute(Qt::WA_X11NetWmWindowTypeDock, true);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    setFocusPolicy(Qt::NoFocus);
    CohesiveGlass::configure(optics_);
    optics_.setFinish(LiquidOpticsRenderer::Finish::Liquid);
    optics_.setOptics(CohesiveGlass::Refraction, CohesiveGlass::Tint, CohesiveGlass::Highlight, CohesiveGlass::Chroma);
    optics_.setMaterial(CohesiveGlass::Clarity, CohesiveGlass::Strength);

    auto *root = new QHBoxLayout(this);
    root->setContentsMargins(10, 4, 10, 4);
    root->setSpacing(4);

    start_ = new StartOrbButton(this);
    connect(start_, &StartOrbButton::leftClicked, this, [this] { popups_.toggleStartMenu(); });
    connect(start_, &StartOrbButton::rightClicked, this, [this](const QPoint &pos) {
        popups_.openStartMenu(pos.x(), pos.y());
    });
    root->addWidget(start_, 0, Qt::AlignVCenter);

    tasksLayout_ = new QHBoxLayout;
    tasksLayout_->setSpacing(4);
    tasksLayout_->setContentsMargins(0, 0, 0, 0);
    root->addLayout(tasksLayout_, 1);
    root->addStretch(1);

    capsule_ = new CapsuleBar(this);
    auto *capsuleLayout = new QHBoxLayout(capsule_);
    capsuleLayout->setContentsMargins(6, 0, 8, 0);
    capsuleLayout->setSpacing(0);

    chevron_ = new SystemIconButton(capsule_);
    TrayItem chevronItem;
    chevronItem.id = QStringLiteral("tray-overflow");
    chevronItem.title = QStringLiteral("托盘");
    chevronItem.iconName = QStringLiteral("ukui-up-symbolic");
    chevronItem.nameIcon = QIcon::fromTheme(QStringLiteral("ukui-up-symbolic"),
                                            QIcon::fromTheme(QStringLiteral("go-up")));
    chevron_->setTrayItem(chevronItem);
    chevron_->setInvertSymbolic(true);
    connect(chevron_, &SystemIconButton::leftClicked, this, [this] {
        if (drawer_ && drawer_->isVisible()) {
            drawer_->hide();
            return;
        }
        if (!drawer_) {
            drawer_ = new TrayDrawer(this);
            connect(drawer_, &TrayDrawer::activateItem, this, [this](const QString &id, const QPoint &pos) {
                tray_.activate(id, pos.x(), pos.y());
            });
            connect(drawer_, &TrayDrawer::menuItem, this, [this](const QString &id, const QPoint &pos) {
                tray_.contextMenu(id, pos.x(), pos.y());
            });
        }
        const QPoint above = chevron_->mapToGlobal(QPoint(0, 0));
        drawer_->present(overflowTray_, above, sniRules_.maxColumns);
    });
    capsuleLayout->addWidget(chevron_, 0, Qt::AlignVCenter);
    systemLayout_ = new QHBoxLayout;
    systemLayout_->setSpacing(0);
    systemLayout_->setContentsMargins(0, 0, 0, 0);
    capsuleLayout->addLayout(systemLayout_);
    capsuleLayout->addSpacing(10);
    readout_ = new MetricsFace(capsule_);
    capsuleLayout->addWidget(readout_, 0, Qt::AlignVCenter);
    capsuleLayout->addSpacing(10);
    clock_ = new ClockFace(capsule_);
    connect(clock_, &ClockFace::leftClicked, this, [this] {
        popups_.toggleCalendar(QRect(clock_->mapToGlobal(QPoint()), clock_->size()));
    });
    capsuleLayout->addWidget(clock_, 0, Qt::AlignVCenter);
    root->addWidget(capsule_, 0, Qt::AlignVCenter);

    ai_ = new AiOrbButton(this);
    connect(ai_, &AiOrbButton::leftClicked, this, [this] {
        popups_.toggleAiStation(QRect(ai_->mapToGlobal(QPoint()), ai_->size()));
    });
    connect(ai_, &AiOrbButton::preferencesRequested, this, [this] {
        popups_.openAiPreferences(QRect(ai_->mapToGlobal(QPoint()), ai_->size()));
    });
    connect(ai_, &AiOrbButton::captureRequested, this, [this](int delayMs) {
        const QRect anchor(ai_->mapToGlobal(QPoint()), ai_->size());
        QTimer::singleShot(delayMs, this, [this, anchor] { popups_.captureAi(anchor); });
    });
    root->addWidget(ai_, 0, Qt::AlignVCenter);

    connect(&tracker_, &EwmhWindowTracker::changed, this, &DockWindow::rebuildTasks);
    trayDebounce_ = new QTimer(this);
    trayDebounce_->setSingleShot(true);
    trayDebounce_->setInterval(80);
    connect(trayDebounce_, &QTimer::timeout, this, &DockWindow::rebuildTray);
    connect(&tray_, &TrayHostService::itemsChanged, this, [this] { trayDebounce_->start(); });

    auto *tick = new QTimer(this);
    connect(tick, &QTimer::timeout, this, [this] {
        clock_->refresh();
        sampleMetrics();
    });
    tick->start(1000);
    clock_->refresh();

    loadStyle();
    loadPins();
    loadSniRules();
    sampleMetrics();
    QTimer::singleShot(3000, this, [this] {
        dumpDiagnostics();
        pinChromeWidgets();
    });
    QTimer::singleShot(5000, this, [this] {
        dumpDiagnostics();
        pinChromeWidgets();
    });
    for (auto *screen : QGuiApplication::screens())
        connect(screen, &QScreen::geometryChanged, this, &DockWindow::placeOnScreen);
    connect(qApp, &QGuiApplication::screenAdded, this, [this](QScreen *screen) {
        connect(screen, &QScreen::geometryChanged, this, &DockWindow::placeOnScreen);
        placeOnScreen();
    });
    connect(qApp, &QGuiApplication::primaryScreenChanged, this, &DockWindow::placeOnScreen);
}

int DockWindow::runningTaskCount() const
{
    int n = 0;
    for (const auto &task : tasks_) {
        if (task.running)
            ++n;
    }
    return n;
}

SniIdentity DockWindow::identityOf(const TrayItem &item) const
{
    SniIdentity id;
    id.id = item.identity.isEmpty() ? item.id : item.identity;
    id.service = item.service;
    id.title = item.title;
    id.iconName = item.iconName;
    id.status = item.status;
    return id;
}

QIcon DockWindow::iconForTask(const DockTask &task) const
{
    if (task.pinned) {
        for (const auto &app : pinned_) {
            if (app.id == task.id)
                return loadPinnedIcon(app, devicePixelRatioF());
        }
    }
    if (!task.windows.isEmpty()) {
        const QIcon live = tracker_.iconFor(task.windows.last());
        if (!live.isNull())
            return live;
    }
    for (const auto &app : pinned_) {
        if (app.id == task.id)
            return loadPinnedIcon(app, devicePixelRatioF());
    }
    return QIcon::fromTheme(QStringLiteral("application-x-executable"));
}

int DockWindow::contentWidth() const
{
    int width = 20 + start_->width() + 8 + 36;
    width += tasks_.size() * 42;
    width += capsule_->sizeHint().width() + 8;
    return width;
}

void DockWindow::loadStyle()
{
    QSettings settings(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/ukui/liquid-panel.ini"),
                       QSettings::IniFormat);
    radius_ = settings.value(QStringLiteral("appearance/radius"), 24).toDouble();
    transparency_ = settings.value(QStringLiteral("appearance/transparency"), 0.18).toDouble();
    centered_ = settings.value(QStringLiteral("layout/panel1/centered"), true).toBool();
    centeredPercent_ = qBound(30, settings.value(QStringLiteral("layout/panel1/centeredLength"), 61).toInt(), 100);
    sniRules_.maxColumns = qBound(3, settings.value(QStringLiteral("tray/maxColumns"), 5).toInt(), 8);
    const bool heat = settings.value(QStringLiteral("controls/showTemperature"), true).toBool();
    const bool net = settings.value(QStringLiteral("controls/showBandwidth"), true).toBool();
    readout_->setChannels(heat, net);
    optics_.setOptics(settings.value(QStringLiteral("appearance/refraction"), CohesiveGlass::Refraction).toDouble(),
                      settings.value(QStringLiteral("appearance/opacity"), CohesiveGlass::Tint).toDouble(),
                      settings.value(QStringLiteral("appearance/highlight"), CohesiveGlass::Highlight).toDouble(),
                      settings.value(QStringLiteral("appearance/chroma"), CohesiveGlass::Chroma).toDouble());
    optics_.setMaterial(settings.value(QStringLiteral("appearance/clarity"), CohesiveGlass::Clarity).toDouble(),
                        settings.value(QStringLiteral("appearance/liquidStrength"), CohesiveGlass::Strength).toDouble());
}

void DockWindow::loadPins()
{
    QSettings panel(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/ukui/panel.conf"),
                    QSettings::IniFormat);
    pinned_ = loadPinnedApps(panel);
}

void DockWindow::loadSniRules()
{
    QSettings panel(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/ukui/panel.conf"),
                    QSettings::IniFormat);
    panel.beginGroup(QStringLiteral("statusnotifier"));
    sniRules_.showApp = splitConfList(panel.value(QStringLiteral("showApp")));
    sniRules_.hideApp = splitConfList(panel.value(QStringLiteral("hideApp")));
    sniRules_.fixedApp = splitConfList(panel.value(QStringLiteral("fixedApp")));
    panel.endGroup();
}

void DockWindow::placeOnScreen()
{
    QScreen *screen = QGuiApplication::primaryScreen();
    if (!screen)
        return;
    const QRect geo = screen->geometry();
    const auto place = placeBottomDock(geo, contentWidth(), logicalHeight_, centeredPercent_, maxPercent_, centered_);
    setGeometry(place.x, place.y, place.width, place.height);
    strut_.setTargetScreen(screen);
    strut_.setLogicalHeight(logicalHeight_);
    strut_.apply();
    rebuildGlass();
}

void DockWindow::rebuildGlass()
{
    QScreen *screen = QGuiApplication::screenAt(geometry().center());
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (!screen)
        return;
    wallpaper_.reload();
    QImage sample = wallpaper_.sample(geometry(), screen->geometry(), screen->devicePixelRatio());
    if (sample.isNull()) {
        sample = QImage(size() * screen->devicePixelRatio(), QImage::Format_RGB32);
        sample.setDevicePixelRatio(screen->devicePixelRatio());
        sample.fill(QColor(32, 40, 52));
    }
    optics_.setWallpaper(sample);
    const QRect local(QPoint(), size());
    glass_ = optics_.renderPanel(local, radius_, GlassCorners::path(QRectF(local), radius_));
    update();
}

void DockWindow::pinChromeWidgets()
{
    if (start_)
        start_->raise();
    if (ai_)
        ai_->raise();
}

void DockWindow::dumpDiagnostics() const
{
    QStringList visible;
    for (const auto &item : visibleTray_)
        visible.append(item.identity.isEmpty() ? item.id : item.identity);
    QStringList overflow;
    for (const auto &item : overflowTray_)
        overflow.append(item.identity.isEmpty() ? item.id : item.identity);
    QStringList taskSlots;
    for (const auto &task : tasks_)
        taskSlots.append(task.id + (task.running ? QStringLiteral("*") : QString()));
    std::fprintf(stderr, "kylin-liquid-dock SNI total=%d visible(%d): %s\n",
                 tray_.items().size(), visible.size(), qPrintable(visible.join(QStringLiteral(", "))));
    std::fprintf(stderr, "kylin-liquid-dock SNI overflow(%d): %s\n", overflow.size(),
                 qPrintable(overflow.join(QStringLiteral(", "))));
    std::fprintf(stderr, "kylin-liquid-dock tasks(%d): %s\n", taskSlots.size(),
                 qPrintable(taskSlots.join(QStringLiteral(", "))));
    std::fprintf(stderr, "kylin-liquid-dock showApp(%d) fixedApp(%d)\n", sniRules_.showApp.size(),
                 sniRules_.fixedApp.size());
}

void DockWindow::rebuildTasks()
{
    tasks_ = mergePinnedAndRunning(pinned_, tracker_.windows());
    while (taskButtons_.size() > tasks_.size()) {
        auto *button = taskButtons_.takeLast();
        tasksLayout_->removeWidget(button);
        button->hide();
        button->setParent(nullptr);
        button->deleteLater();
    }
    for (int i = 0; i < tasks_.size(); ++i) {
        TaskSlotButton *button = nullptr;
        if (i < taskButtons_.size()) {
            button = taskButtons_[i];
        } else {
            button = new TaskSlotButton;
            button->hide();
            connect(button, &TaskSlotButton::leftClicked, this, [this, button] { handleTaskClick(button->task()); });
            connect(button, &TaskSlotButton::menuRequested, this, [this, button](const QPoint &) {
                handleTaskMenu(button, button->task());
            });
            tasksLayout_->addWidget(button, 0, Qt::AlignVCenter);
            taskButtons_.append(button);
        }
        button->setTask(tasks_[i], iconForTask(tasks_[i]));
        button->show();
    }
    pinChromeWidgets();
    placeOnScreen();
}

void DockWindow::rebuildTray()
{
    visibleTray_ = sniOrderedVisible(tray_.items(), sniRules_, [this](const TrayItem &item) { return identityOf(item); });
    overflowTray_ = sniOverflowItems(tray_.items(), sniRules_, [this](const TrayItem &item) { return identityOf(item); });
    discardLayoutWidgets(systemLayout_);
    systemButtons_.clear();
    for (const auto &item : visibleTray_) {
        auto *button = new SystemIconButton;
        button->hide();
        button->setTrayItem(item);
        button->setInvertSymbolic(true);
        connect(button, &SystemIconButton::leftClicked, this, [this, button] { handleSystemLeft(button->item(), button); });
        connect(button, &SystemIconButton::rightClicked, this, [this, button](const QPoint &pos) {
            tray_.contextMenu(button->item().id, pos.x(), pos.y());
        });
        systemLayout_->addWidget(button);
        button->show();
        systemButtons_.append(button);
    }
    const int chevronRight = chevron_->width();
    const int sysWidth = visibleTray_.size() * 25;
    QVector<int> seps;
    seps.append(6 + chevronRight + sysWidth + 5);
    seps.append(6 + chevronRight + sysWidth + 10 + readout_->width() + 5);
    capsule_->setSeparatorXs(seps);
    capsule_->adjustSize();
    pinChromeWidgets();
    placeOnScreen();
}

void DockWindow::sampleMetrics()
{
    static QElapsedTimer clock;
    if (!clock.isValid())
        clock.start();
    bool ok = false;
    const auto net = metrics_.network(&ok);
    const auto rates = metrics_.updateNetwork(net, clock.elapsed());
    const auto heat = metrics_.temperature(clock.elapsed());
    readout_->setValues(heat.current, heat.peak, rates.down, rates.up, rates.valid);
}

void DockWindow::handleTaskClick(const DockTask &task)
{
    if (!task.running) {
        if (!task.desktopPath.isEmpty()) {
            if (!QProcess::startDetached(QStringLiteral("gtk-launch"), {QFileInfo(task.desktopPath).fileName()})) {
                if (!task.exec.isEmpty())
                    QProcess::startDetached(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), task.exec});
            }
        } else if (!task.exec.isEmpty()) {
            QProcess::startDetached(QStringLiteral("/bin/sh"), {QStringLiteral("-c"), task.exec});
        }
        return;
    }
    EwmhTaskGroup group;
    group.windows = task.windows;
    group.active = task.active;
    tracker_.toggleGroup(group);
}

void DockWindow::handleTaskMenu(TaskSlotButton *button, const DockTask &task)
{
    QMenu menu(this);
    if (!task.exec.isEmpty() || !task.desktopPath.isEmpty()) {
        menu.addAction(QStringLiteral("启动新窗口"), this, [this, task] {
            DockTask fresh = task;
            fresh.running = false;
            handleTaskClick(fresh);
        });
    }
    menu.addAction(QStringLiteral("激活"), this, [this, task] {
        if (!task.windows.isEmpty())
            tracker_.activate(task.windows.last());
    });
    menu.addAction(QStringLiteral("最小化"), this, [this, task] {
        for (quint32 id : task.windows)
            tracker_.minimize(id);
    });
    menu.addAction(QStringLiteral("关闭"), this, [this, task] {
        for (quint32 id : task.windows)
            tracker_.closeWindow(id);
    });
    menu.exec(button->mapToGlobal(QPoint(0, -8)));
}

void DockWindow::handleSystemLeft(const TrayItem &item, QWidget *anchor)
{
    const QString page = sniControlPage(identityOf(item));
    if (page.isEmpty()) {
        const QPoint pos = anchor->mapToGlobal(anchor->rect().center());
        tray_.activate(item.id, pos.x(), pos.y());
        return;
    }
    popups_.openControlCenter(QRect(anchor->mapToGlobal(QPoint()), anchor->size()), page);
}

void DockWindow::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QPainterPath path = GlassCorners::path(QRectF(rect()), radius_);
    if (!glass_.isNull())
        painter.drawImage(rect(), glass_);
    else {
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(20, 26, 34, 200));
        painter.drawPath(path);
    }
}

void DockWindow::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    placeOnScreen();
    strut_.apply();
    tracker_.refresh();
    rebuildTasks();
    rebuildTray();
}

void DockWindow::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    rebuildGlass();
}
