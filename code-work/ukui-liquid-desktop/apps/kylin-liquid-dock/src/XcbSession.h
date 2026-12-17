#pragma once
#include <QGuiApplication>
#include <xcb/xcb.h>
#include <cstring>

inline bool liquidDockIsXcb()
{
    return QGuiApplication::platformName() == QLatin1String("xcb");
}

inline xcb_atom_t xcbIntern(xcb_connection_t *conn, const char *name)
{
    auto cookie = xcb_intern_atom(conn, 0, static_cast<uint16_t>(std::strlen(name)), name);
    auto *reply = xcb_intern_atom_reply(conn, cookie, nullptr);
    const xcb_atom_t atom = reply ? reply->atom : XCB_ATOM_NONE;
    std::free(reply);
    return atom;
}

struct XcbSession {
    xcb_connection_t *connection = nullptr;
    xcb_window_t root = XCB_WINDOW_NONE;
    int screenHeight = 0;
    XcbSession()
    {
        int screen = 0;
        connection = xcb_connect(nullptr, &screen);
        if (!connection || xcb_connection_has_error(connection)) {
            connection = nullptr;
            return;
        }
        auto roots = xcb_setup_roots_iterator(xcb_get_setup(connection));
        while (screen > 0 && roots.rem) {
            xcb_screen_next(&roots);
            --screen;
        }
        if (!roots.rem)
            return;
        root = roots.data->root;
        screenHeight = roots.data->height_in_pixels;
    }
    ~XcbSession()
    {
        if (connection)
            xcb_disconnect(connection);
    }
    XcbSession(const XcbSession &) = delete;
    XcbSession &operator=(const XcbSession &) = delete;
};
