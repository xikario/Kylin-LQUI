#pragma once
#include <QString>
#include <QStringList>
#include <QVector>
#include <cstdint>

enum class EwmhWindowType {
    Normal,
    Dialog,
    Utility,
    Dock,
    Desktop,
    Splash,
    Notification,
    Toolbar,
    Menu,
    Other
};

struct EwmhWindowState {
    bool skipTaskbar = false;
    bool skipPager = false;
    bool hidden = false;
    bool demandsAttention = false;
};

struct EwmhWindowInfo {
    quint32 id = 0;
    quint32 transientFor = 0;
    quint32 wmHintsFlags = 0;
    QString title;
    QString wmClass;
    QString instanceName;
    EwmhWindowType type = EwmhWindowType::Normal;
    EwmhWindowState state;
    bool active = false;
};

// ICCCM WM_HINTS.flags bit 8. Never treat a non-zero flags word as urgent.
constexpr quint32 kEwmhXUrgencyHint = 1u << 8;

inline bool ewmhHasUrgencyHint(quint32 wmHintsFlags)
{
    return (wmHintsFlags & kEwmhXUrgencyHint) != 0;
}

inline bool ewmhDemandsAttention(const EwmhWindowInfo &window)
{
    return window.state.demandsAttention || ewmhHasUrgencyHint(window.wmHintsFlags);
}

struct EwmhTaskGroup {
    QString id;
    QString title;
    QVector<quint32> windows;
    bool active = false;
    bool hidden = false;
    bool urgent = false;
};

inline bool ewmhTypeShowsOnTaskbar(EwmhWindowType type)
{
    switch (type) {
    case EwmhWindowType::Dock:
    case EwmhWindowType::Desktop:
    case EwmhWindowType::Splash:
    case EwmhWindowType::Notification:
    case EwmhWindowType::Utility:
    case EwmhWindowType::Toolbar:
    case EwmhWindowType::Menu:
    case EwmhWindowType::Dialog:
        return false;
    default:
        return true;
    }
}

inline bool ewmhClassShowsOnTaskbar(const QString &wmClass, const QString &instanceName)
{
    const QString hay = (wmClass + QLatin1Char(' ') + instanceName).toLower();
    const QStringList skip = {QStringLiteral("ukui-panel"), QStringLiteral("kylin-liquid-dock"),
                              QStringLiteral("liquid-cli"), QStringLiteral("ukui-kaishicaidan"),
                              QStringLiteral("dsh-pet"), QStringLiteral("desktop-pet")};
    for (const QString &token : skip) {
        if (hay.contains(token))
            return false;
    }
    return true;
}

inline bool ewmhTransientShowsOnTaskbar(quint32 transientFor, quint32 windowId, quint32 root,
                                        EwmhWindowType parentType, bool parentKnown)
{
    if (transientFor == 0 || transientFor == windowId || (root != 0 && transientFor == root))
        return true;
    if (!parentKnown)
        return true;
    switch (parentType) {
    case EwmhWindowType::Normal:
    case EwmhWindowType::Dialog:
    case EwmhWindowType::Utility:
        return false;
    default:
        return true;
    }
}

inline bool ewmhShowsOnTaskbar(EwmhWindowType type, const EwmhWindowState &state)
{
    if (state.skipTaskbar)
        return false;
    return ewmhTypeShowsOnTaskbar(type);
}

inline bool ewmhShowsOnTaskbar(const EwmhWindowInfo &window, quint32 root = 0,
                               EwmhWindowType parentType = EwmhWindowType::Other, bool parentKnown = false)
{
    if (!ewmhShowsOnTaskbar(window.type, window.state))
        return false;
    if (!ewmhClassShowsOnTaskbar(window.wmClass, window.instanceName))
        return false;
    if (!ewmhTransientShowsOnTaskbar(window.transientFor, window.id, root, parentType, parentKnown))
        return false;
    return true;
}

inline QString ewmhGroupId(const EwmhWindowInfo &window)
{
    if (!window.wmClass.isEmpty())
        return window.wmClass.toLower();
    if (!window.instanceName.isEmpty())
        return window.instanceName.toLower();
    return QString::number(window.id);
}

inline QVector<EwmhTaskGroup> ewmhGroupWindows(const QVector<EwmhWindowInfo> &windows)
{
    QVector<EwmhTaskGroup> groups;
    QStringList order;
    for (const auto &window : windows) {
        if (!ewmhShowsOnTaskbar(window))
            continue;
        const QString id = ewmhGroupId(window);
        int index = order.indexOf(id);
        if (index < 0) {
            EwmhTaskGroup group;
            group.id = id;
            group.title = window.title;
            groups.append(group);
            order.append(id);
            index = groups.size() - 1;
            groups[index].hidden = window.state.hidden;
        }
        auto &group = groups[index];
        group.windows.append(window.id);
        group.active = group.active || window.active;
        group.urgent = group.urgent || ewmhDemandsAttention(window);
        group.hidden = group.hidden && window.state.hidden;
        if (group.title.isEmpty())
            group.title = window.title;
    }
    return groups;
}

enum class EwmhClickAction { Activate, Minimize };

inline EwmhClickAction ewmhTaskClickAction(bool groupIsActive)
{
    return groupIsActive ? EwmhClickAction::Minimize : EwmhClickAction::Activate;
}

inline QStringList ewmhParseWmClass(const QByteArray &bytes)
{
    const auto parts = bytes.split('\0');
    QStringList names;
    for (const auto &part : parts) {
        if (!part.isEmpty())
            names.append(QString::fromLocal8Bit(part));
    }
    return names;
}

inline QString ewmhParseUtf8Name(const QByteArray &bytes)
{
    return QString::fromUtf8(bytes.constData(), bytes.size()).trimmed();
}

struct TrayItemAddress {
    QString service;
    QString path;
};

inline TrayItemAddress parseStatusNotifierAddress(const QString &registered)
{
    TrayItemAddress address;
    const int slash = registered.indexOf(QLatin1Char('/'));
    if (slash > 0) {
        address.service = registered.left(slash);
        address.path = registered.mid(slash);
    } else {
        address.service = registered;
        address.path = QStringLiteral("/StatusNotifierItem");
    }
    return address;
}
