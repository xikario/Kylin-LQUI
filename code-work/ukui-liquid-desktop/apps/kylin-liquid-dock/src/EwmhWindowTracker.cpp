#include "EwmhWindowTracker.h"
#include "EwmhProperty.h"
#include <QIcon>
#include <QImage>
#include <QSocketNotifier>
#include <QTimer>
#include "XcbSession.h"
#include <xcb/xcb.h>
#include <cstring>

namespace {
constexpr quint32 kIconicState = 3;
constexpr quint32 kPagerSource = 2;
}

EwmhWindowTracker::EwmhWindowTracker(QObject *parent)
    : QObject(parent)
{
    if (!liquidDockIsXcb())
        return;
    int screen = 0;
    auto *conn = xcb_connect(nullptr, &screen);
    if (!conn || xcb_connection_has_error(conn))
        return;
    connection_ = conn;
    auto roots = xcb_setup_roots_iterator(xcb_get_setup(conn));
    while (screen > 0 && roots.rem) {
        xcb_screen_next(&roots);
        --screen;
    }
    if (!roots.rem)
        return;
    root_ = roots.data->root;
    atoms_.netClientList = intern("_NET_CLIENT_LIST");
    atoms_.netActive = intern("_NET_ACTIVE_WINDOW");
    atoms_.netState = intern("_NET_WM_STATE");
    atoms_.netType = intern("_NET_WM_WINDOW_TYPE");
    atoms_.netName = intern("_NET_WM_NAME");
    atoms_.netIcon = intern("_NET_WM_ICON");
    atoms_.utf8 = intern("UTF8_STRING");
    atoms_.wmChangeState = intern("WM_CHANGE_STATE");
    atoms_.netClose = intern("_NET_CLOSE_WINDOW");
    atoms_.wmState = intern("WM_STATE");
    atoms_.skipTaskbar = intern("_NET_WM_STATE_SKIP_TASKBAR");
    atoms_.hidden = intern("_NET_WM_STATE_HIDDEN");
    atoms_.demandsAttention = intern("_NET_WM_STATE_DEMANDS_ATTENTION");
    atoms_.typeDock = intern("_NET_WM_WINDOW_TYPE_DOCK");
    atoms_.typeDesktop = intern("_NET_WM_WINDOW_TYPE_DESKTOP");
    atoms_.typeSplash = intern("_NET_WM_WINDOW_TYPE_SPLASH");
    atoms_.typeNotification = intern("_NET_WM_WINDOW_TYPE_NOTIFICATION");
    atoms_.typeDialog = intern("_NET_WM_WINDOW_TYPE_DIALOG");
    atoms_.typeUtility = intern("_NET_WM_WINDOW_TYPE_UTILITY");
    atoms_.typeNormal = intern("_NET_WM_WINDOW_TYPE_NORMAL");
    atoms_.typeToolbar = intern("_NET_WM_WINDOW_TYPE_TOOLBAR");
    atoms_.typeMenu = intern("_NET_WM_WINDOW_TYPE_MENU");
    atoms_.wmHints = intern("WM_HINTS");
    atoms_.wmTransient = intern("WM_TRANSIENT_FOR");

    auto *attr = xcb_get_window_attributes_reply(conn, xcb_get_window_attributes(conn, root_), nullptr);
    uint32_t mask = attr ? attr->your_event_mask : 0;
    std::free(attr);
    mask |= XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_change_window_attributes(conn, root_, XCB_CW_EVENT_MASK, &mask);
    xcb_flush(conn);
    // This connection already receives root property changes; listening on
    // Qt's connection as well would process those same changes twice.
    notifier_ = new QSocketNotifier(xcb_get_file_descriptor(conn), QSocketNotifier::Read, this);
    connect(notifier_, &QSocketNotifier::activated, this, &EwmhWindowTracker::drainEvents);
    refresh();
}

void EwmhWindowTracker::drainEvents()
{
    auto *conn = static_cast<xcb_connection_t *>(connection_);
    if (!conn || xcb_connection_has_error(conn)) {
        if (notifier_) notifier_->setEnabled(false);
        return;
    }
    bool dirty = false;
    while (auto *event = xcb_poll_for_event(conn)) {
        if ((event->response_type & 0x7f) == XCB_PROPERTY_NOTIFY) {
            const auto *property = reinterpret_cast<const xcb_property_notify_event_t *>(event);
            if (property->window == root_ && (property->atom == atoms_.netClientList || property->atom == atoms_.netActive))
                dirty = true;
        }
        std::free(event);
    }
    if (dirty && !refreshPending_) {
        refreshPending_ = true;
        QTimer::singleShot(0, this, [this] {
            if (refreshPending_) refresh();
        });
    }
}

EwmhWindowTracker::~EwmhWindowTracker()
{
    if (notifier_) notifier_->setEnabled(false);
    if (connection_)
        xcb_disconnect(static_cast<xcb_connection_t *>(connection_));
}

quint32 EwmhWindowTracker::intern(const char *name)
{
    auto *conn = static_cast<xcb_connection_t *>(connection_);
    auto cookie = xcb_intern_atom(conn, 0, static_cast<uint16_t>(std::strlen(name)), name);
    auto *reply = xcb_intern_atom_reply(conn, cookie, nullptr);
    const quint32 atom = reply ? reply->atom : 0;
    std::free(reply);
    return atom;
}

QByteArray EwmhWindowTracker::property(quint32 window, quint32 atom, quint32 type, uint32_t limit) const
{
    auto *conn = static_cast<xcb_connection_t *>(connection_);
    auto *reply = xcb_get_property_reply(conn, xcb_get_property(conn, 0, window, atom, type, 0, limit), nullptr);
    if (!reply)
        return {};
    const QByteArray value(static_cast<const char *>(xcb_get_property_value(reply)), xcb_get_property_value_length(reply));
    std::free(reply);
    return value;
}

QVector<quint32> EwmhWindowTracker::cardinals(quint32 window, quint32 atom, uint32_t limit) const
{
    return ewmhUnpackU32(property(window, atom, XCB_ATOM_CARDINAL, limit));
}

QVector<quint32> EwmhWindowTracker::windowsOf(quint32 window, quint32 atom, uint32_t limit) const
{
    QByteArray bytes = property(window, atom, XCB_ATOM_WINDOW, limit);
    if (bytes.isEmpty())
        bytes = property(window, atom, XCB_ATOM_ANY, limit);
    return ewmhUnpackU32(bytes);
}

QVector<quint32> EwmhWindowTracker::atomsOf(quint32 window, quint32 atom, uint32_t limit) const
{
    QByteArray bytes = property(window, atom, XCB_ATOM_ATOM, limit);
    if (bytes.isEmpty())
        bytes = property(window, atom, XCB_ATOM_ANY, limit);
    return ewmhUnpackU32(bytes);
}

EwmhWindowType EwmhWindowTracker::classify(const QVector<quint32> &types) const
{
    for (quint32 type : types) {
        if (type == atoms_.typeDock)
            return EwmhWindowType::Dock;
        if (type == atoms_.typeDesktop)
            return EwmhWindowType::Desktop;
        if (type == atoms_.typeSplash)
            return EwmhWindowType::Splash;
        if (type == atoms_.typeNotification)
            return EwmhWindowType::Notification;
        if (type == atoms_.typeToolbar)
            return EwmhWindowType::Toolbar;
        if (type == atoms_.typeMenu)
            return EwmhWindowType::Menu;
        if (type == atoms_.typeUtility)
            return EwmhWindowType::Utility;
        if (type == atoms_.typeDialog)
            return EwmhWindowType::Dialog;
    }
    return EwmhWindowType::Normal;
}

EwmhWindowState EwmhWindowTracker::readState(quint32 window) const
{
    // Typed ATOM only: ANY fallback can decode WM_HINTS cardinals as fake atoms.
    const auto listed = ewmhUnpackU32(property(window, atoms_.netState, XCB_ATOM_ATOM, 64));
    EwmhWindowState state;
    for (quint32 atom : listed) {
        if (atom == 0)
            continue;
        if (atoms_.skipTaskbar && atom == atoms_.skipTaskbar)
            state.skipTaskbar = true;
        if (atoms_.hidden && atom == atoms_.hidden)
            state.hidden = true;
        if (atoms_.demandsAttention && atom == atoms_.demandsAttention)
            state.demandsAttention = true;
    }
    return state;
}

QString EwmhWindowTracker::readTitle(quint32 window) const
{
    QString title = ewmhParseUtf8Name(property(window, atoms_.netName, atoms_.utf8, 4096));
    if (title.isEmpty())
        title = QString::fromLocal8Bit(property(window, XCB_ATOM_WM_NAME, XCB_ATOM_STRING, 4096)).trimmed();
    return title;
}

QIcon EwmhWindowTracker::readIcon(quint32 window, const QString &wmClass) const
{
    const auto data = cardinals(window, atoms_.netIcon, 262144);
    QIcon icon;
    int i = 0;
    while (i + 2 < data.size()) {
        const int width = static_cast<int>(data[i]);
        const int height = static_cast<int>(data[i + 1]);
        i += 2;
        if (width <= 0 || height <= 0 || width > 512 || height > 512)
            break;
        const int pixels = width * height;
        if (i + pixels > data.size())
            break;
        QImage image(width, height, QImage::Format_ARGB32);
        for (int y = 0; y < height; ++y) {
            auto *line = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = 0; x < width; ++x)
                line[x] = static_cast<QRgb>(data[i + y * width + x]);
        }
        icon.addPixmap(QPixmap::fromImage(image));
        i += pixels;
    }
    if (icon.isNull() && !wmClass.isEmpty())
        icon = QIcon::fromTheme(wmClass.toLower());
    if (icon.isNull())
        icon = QIcon::fromTheme(QStringLiteral("application-x-executable"));
    return icon;
}

void EwmhWindowTracker::sendClient(quint32 destination, quint32 type, quint32 a, quint32 b, quint32 c)
{
    auto *conn = static_cast<xcb_connection_t *>(connection_);
    xcb_client_message_event_t event{};
    event.response_type = XCB_CLIENT_MESSAGE;
    event.format = 32;
    event.window = destination;
    event.type = type;
    event.data.data32[0] = a;
    event.data.data32[1] = b;
    event.data.data32[2] = c;
    const uint32_t mask = XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY;
    xcb_send_event(conn, 0, root_, mask, reinterpret_cast<const char *>(&event));
    xcb_flush(conn);
}

void EwmhWindowTracker::refresh()
{
    refreshPending_ = false;
    if (!connection_ || !root_)
        return;
    const auto clients = windowsOf(root_, atoms_.netClientList, 4096);
    const auto activeList = windowsOf(root_, atoms_.netActive, 1);
    const quint32 active = activeList.isEmpty() ? 0 : activeList.first();

    QVector<EwmhWindowInfo> next;
    QHash<quint32, QIcon> icons;
    next.reserve(clients.size());
    for (quint32 id : clients) {
        if (id == 0)
            continue;
        const auto classNames = ewmhParseWmClass(property(id, XCB_ATOM_WM_CLASS, XCB_ATOM_STRING, 1024));
        EwmhWindowInfo info;
        info.id = id;
        info.instanceName = classNames.value(0);
        info.wmClass = classNames.value(1, classNames.value(0));
        info.title = readTitle(id);
        info.type = classify(atomsOf(id, atoms_.netType, 16));
        info.state = readState(id);
        const auto trans = windowsOf(id, atoms_.wmTransient, 1);
        info.transientFor = trans.isEmpty() ? 0 : trans.first();
        const auto hints = ewmhUnpackU32(property(id, atoms_.wmHints, XCB_ATOM_ANY, 18));
        info.wmHintsFlags = hints.isEmpty() ? 0 : hints.first();
        info.active = id == active;
        EwmhWindowType parentType = EwmhWindowType::Other;
        bool parentKnown = false;
        if (info.transientFor && info.transientFor != id && info.transientFor != root_) {
            parentType = classify(atomsOf(info.transientFor, atoms_.netType, 16));
            parentKnown = true;
        }
        if (!ewmhShowsOnTaskbar(info, root_, parentType, parentKnown))
            continue;
        icons.insert(id, readIcon(id, info.wmClass));
        next.append(info);
    }
    windows_ = next;
    groups_ = ewmhGroupWindows(windows_);
    icons_ = icons;
    // Synchronous property replies can leave events in XCB's queue without
    // another readable socket notification. Schedule any follow-up here.
    drainEvents();
    emit changed();
}

void EwmhWindowTracker::activate(quint32 window)
{
    sendClient(window, atoms_.netActive, kPagerSource, XCB_CURRENT_TIME, 0);
}

void EwmhWindowTracker::minimize(quint32 window)
{
    // ICCCM §4.1.4: WM_CHANGE_STATE must be sent to the root window with
    // SubstructureRedirect | SubstructureNotify so KWin/ukwm handles it.
    sendClient(window, atoms_.wmChangeState, kIconicState, 0, 0);
}

void EwmhWindowTracker::closeWindow(quint32 window)
{
    sendClient(window, atoms_.netClose, XCB_CURRENT_TIME, kPagerSource);
}

void EwmhWindowTracker::toggleGroup(const EwmhTaskGroup &group)
{
    if (group.windows.isEmpty())
        return;
    if (ewmhTaskClickAction(group.active) == EwmhClickAction::Minimize) {
        for (quint32 id : group.windows)
            minimize(id);
        return;
    }
    activate(group.windows.last());
}
