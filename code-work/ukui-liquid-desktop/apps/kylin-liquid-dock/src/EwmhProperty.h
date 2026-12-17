#pragma once
#include <QByteArray>
#include <QVector>
#include <cstring>
#include <cstdint>

// ICCCM / EWMH 32-bit atoms used by xcb without requiring xcb.h in tests.
constexpr quint32 kEwmhAtomAny = 0;
constexpr quint32 kEwmhAtomCardinal = 6;
constexpr quint32 kEwmhAtomWindow = 33;

inline QVector<quint32> ewmhUnpackU32(const QByteArray &bytes)
{
    QVector<quint32> values(bytes.size() / 4);
    if (!values.isEmpty())
        std::memcpy(values.data(), bytes.constData(), static_cast<size_t>(values.size()) * 4);
    return values;
}

// XCB returns an empty value when the requested type does not match the
// property. _NET_CLIENT_LIST and _NET_ACTIVE_WINDOW are WINDOW, not CARDINAL.
inline QByteArray ewmhTypedProperty(quint32 requestedType, quint32 actualType, const QByteArray &payload)
{
    if (requestedType == kEwmhAtomAny || requestedType == actualType)
        return payload;
    return {};
}

inline QVector<quint32> ewmhReadWindowList(const QByteArray &asWindow, const QByteArray &asAny)
{
    const QByteArray bytes = asWindow.isEmpty() ? asAny : asWindow;
    return ewmhUnpackU32(bytes);
}

inline quint32 ewmhReadActiveWindow(const QByteArray &asWindow, const QByteArray &asAny)
{
    const auto ids = ewmhReadWindowList(asWindow, asAny);
    return ids.isEmpty() ? 0 : ids.first();
}
