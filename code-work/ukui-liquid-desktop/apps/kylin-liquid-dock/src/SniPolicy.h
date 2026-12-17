#pragma once
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVector>
#include <algorithm>

enum class SniLane { Visible, Overflow, Hidden };

struct SniIdentity {
    QString id;
    QString service;
    QString title;
    QString iconName;
    QString status;
};

struct SniRules {
    QStringList showApp;
    QStringList hideApp;
    QStringList fixedApp;
    int maxColumns = 5;
};

inline QStringList splitConfList(const QString &value)
{
    QStringList items;
    for (const QString &part : value.split(QLatin1Char(','))) {
        const QString trimmed = part.trimmed();
        if (!trimmed.isEmpty())
            items.append(trimmed);
    }
    return items;
}

inline QStringList splitConfList(const QVariant &value)
{
    if (value.canConvert<QStringList>()) {
        const QStringList listed = value.toStringList();
        if (listed.size() > 1) {
            QStringList trimmed;
            for (const QString &part : listed) {
                const QString item = part.trimmed();
                if (!item.isEmpty())
                    trimmed.append(item);
            }
            return trimmed;
        }
        if (listed.size() == 1)
            return splitConfList(listed.first());
    }
    return splitConfList(value.toString());
}

inline bool sniIsPassive(const SniIdentity &item)
{
    return item.status.compare(QLatin1String("Passive"), Qt::CaseInsensitive) == 0;
}

inline bool sniTokenMatch(const SniIdentity &item, const QString &token)
{
    const QString needle = token.trimmed();
    if (needle.isEmpty())
        return false;
    const QStringList haystack = {item.id, item.service, item.title, item.iconName};
    for (const QString &hay : haystack) {
        if (hay.compare(needle, Qt::CaseInsensitive) == 0)
            return true;
        if (needle.size() >= 3 && !hay.isEmpty() && hay.contains(needle, Qt::CaseInsensitive))
            return true;
        if (hay.size() >= 3 && needle.size() >= 3 && needle.contains(hay, Qt::CaseInsensitive))
            return true;
    }
    return false;
}

inline bool sniListed(const SniIdentity &item, const QStringList &list)
{
    for (const QString &token : list) {
        if (sniTokenMatch(item, token))
            return true;
    }
    return false;
}

inline QString sniControlPage(const SniIdentity &item)
{
    const QString hay = (item.id + QLatin1Char(' ') + item.service + QLatin1Char(' ')
                         + item.title + QLatin1Char(' ') + item.iconName).toLower();
    if (hay.contains(QLatin1String("kylin-nm")) || hay.contains(QLatin1String("network")))
        return QStringLiteral("wifi");
    if (hay.contains(QLatin1String("volume")) || hay.contains(QLatin1String("sound")))
        return QStringLiteral("sound");
    if (hay.contains(QLatin1String("power")))
        return QStringLiteral("power");
    if (hay.contains(QLatin1String("bluetooth")))
        return QStringLiteral("bluetooth");
    if (hay.contains(QLatin1String("sidebar")) || hay.contains(QLatin1String("notification")))
        return QStringLiteral("notifications");
    return {};
}

inline SniLane sniClassify(const SniIdentity &item, const SniRules &rules)
{
    if (sniIsPassive(item))
        return SniLane::Hidden;
    if (sniListed(item, rules.showApp) || sniListed(item, rules.fixedApp))
        return SniLane::Visible;
    if (sniListed(item, rules.hideApp))
        return SniLane::Overflow;
    return SniLane::Overflow;
}

inline int sniShowRank(const SniIdentity &item, const SniRules &rules)
{
    const QStringList order = rules.showApp + rules.fixedApp;
    for (int i = 0; i < order.size(); ++i) {
        if (sniTokenMatch(item, order[i]))
            return i;
    }
    return order.size() + 100;
}

template <typename Item, typename IdentityOf>
inline QVector<Item> sniOrderedVisible(const QVector<Item> &items, const SniRules &rules, IdentityOf identityOf)
{
    QVector<Item> visible;
    for (const auto &item : items) {
        if (sniClassify(identityOf(item), rules) == SniLane::Visible)
            visible.append(item);
    }
    std::sort(visible.begin(), visible.end(), [&](const Item &a, const Item &b) {
        return sniShowRank(identityOf(a), rules) < sniShowRank(identityOf(b), rules);
    });
    return visible;
}

template <typename Item, typename IdentityOf>
inline QVector<Item> sniOverflowItems(const QVector<Item> &items, const SniRules &rules, IdentityOf identityOf)
{
    QVector<Item> overflow;
    for (const auto &item : items) {
        if (sniClassify(identityOf(item), rules) == SniLane::Overflow)
            overflow.append(item);
    }
    return overflow;
}
