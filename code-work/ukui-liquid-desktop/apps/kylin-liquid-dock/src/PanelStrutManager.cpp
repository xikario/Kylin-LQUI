#include "PanelStrutManager.h"
#include <QGuiApplication>
#include <QScreen>
#include <QWidget>
#include <cstring>

namespace {
void setAtomList(xcb_connection_t *conn, xcb_window_t win, xcb_atom_t property,
                 const xcb_atom_t *atoms, uint32_t count)
{
    xcb_change_property(conn, XCB_PROP_MODE_REPLACE, win, property, XCB_ATOM_ATOM, 32, count, atoms);
}
}

PanelStrutManager::PanelStrutManager(QWidget *panel, QObject *parent)
    : QObject(parent), panel_(panel)
{
    connect(qApp, &QGuiApplication::screenAdded, this, [this](QScreen *screen) {
        connectScreen(screen);
        apply();
    });
    connect(qApp, &QGuiApplication::screenRemoved, this, [this](QScreen *) { apply(); });
    connect(qApp, &QGuiApplication::primaryScreenChanged, this, [this](QScreen *) { apply(); });
    if (liquidDockIsXcb())
        xcb_ = std::make_unique<XcbSession>();
    for (auto *screen : QGuiApplication::screens())
        connectScreen(screen);
}

void PanelStrutManager::connectScreen(QScreen *screen)
{
    if (!screen)
        return;
    connect(screen, &QScreen::geometryChanged, this, [this] { apply(); }, Qt::UniqueConnection);
    connect(screen, &QScreen::physicalDotsPerInchChanged, this, [this] { apply(); }, Qt::UniqueConnection);
}

void PanelStrutManager::setLogicalHeight(int logicalHeight)
{
    logicalHeight_ = std::max(1, logicalHeight);
}

void PanelStrutManager::setTargetScreen(QScreen *screen)
{
    screen_ = screen;
}

PhysRect PanelStrutManager::physicalRect(const QScreen *screen) const
{
    if (!screen)
        return {};
    const QRect geo = screen->geometry();
    const qreal dpr = screen->devicePixelRatio();
    return PhysRect{
        qRound(geo.x() * dpr),
        qRound(geo.y() * dpr),
        qRound(geo.width() * dpr),
        qRound(geo.height() * dpr)
    };
}

int PanelStrutManager::x11RootHeight() const
{
    if (!xcb_ || !xcb_->connection || !xcb_->root)
        return xcb_ ? xcb_->screenHeight : 0;
    auto *reply = xcb_get_geometry_reply(xcb_->connection, xcb_get_geometry(xcb_->connection, xcb_->root), nullptr);
    const int height = reply ? reply->height : (xcb_ ? xcb_->screenHeight : 0);
    std::free(reply);
    return height;
}

void PanelStrutManager::apply()
{
    if (!panel_ || !xcb_ || !xcb_->connection)
        return;
    xcb_connection_t *conn = xcb_->connection;
    const xcb_window_t win = static_cast<xcb_window_t>(panel_->winId());
    QScreen *target = screen_ ? screen_.data() : QGuiApplication::screenAt(panel_->geometry().center());
    if (!target)
        target = QGuiApplication::primaryScreen();
    if (!target)
        return;

    std::vector<PhysRect> screens;
    screens.reserve(static_cast<size_t>(QGuiApplication::screens().size()));
    for (const auto *screen : QGuiApplication::screens())
        screens.push_back(physicalRect(screen));
    const int computedRoot = virtualRootHeight(screens);
    rootHeight_ = std::max(computedRoot, x11RootHeight());
    const PhysRect phys = physicalRect(target);
    const int physicalHeight = qRound(logicalHeight_ * target->devicePixelRatio());
    last_ = bottomEdgeStrut(rootHeight_, phys, physicalHeight);

    const xcb_atom_t wmType = xcbIntern(conn, "_NET_WM_WINDOW_TYPE");
    const xcb_atom_t dockType = xcbIntern(conn, "_NET_WM_WINDOW_TYPE_DOCK");
    const xcb_atom_t wmState = xcbIntern(conn, "_NET_WM_STATE");
    const xcb_atom_t sticky = xcbIntern(conn, "_NET_WM_STATE_STICKY");
    const xcb_atom_t above = xcbIntern(conn, "_NET_WM_STATE_ABOVE");
    const xcb_atom_t skipPager = xcbIntern(conn, "_NET_WM_STATE_SKIP_PAGER");
    const xcb_atom_t skipTaskbar = xcbIntern(conn, "_NET_WM_STATE_SKIP_TASKBAR");
    const xcb_atom_t strutPartial = xcbIntern(conn, "_NET_WM_STRUT_PARTIAL");
    const xcb_atom_t strut = xcbIntern(conn, "_NET_WM_STRUT");

    setAtomList(conn, win, wmType, &dockType, 1);
    const xcb_atom_t states[] = {sticky, above, skipPager, skipTaskbar};
    setAtomList(conn, win, wmState, states, 4);
    xcb_change_property(conn, XCB_PROP_MODE_REPLACE, win, strutPartial, XCB_ATOM_CARDINAL, 32, 12, last_.values.data());
    xcb_change_property(conn, XCB_PROP_MODE_REPLACE, win, strut, XCB_ATOM_CARDINAL, 32, 4, last_.values.data());
    xcb_flush(conn);
}
