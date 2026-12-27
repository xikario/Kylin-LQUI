#pragma once
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QString>

struct ClaudeQuota {
    int used5h = -1, rem5h = -1;
    QString reset5h;
    int used7d = -1, rem7d = -1;
    QString reset7d;
    bool valid = false;
    bool operator==(const ClaudeQuota &o) const {
        return used5h == o.used5h && rem5h == o.rem5h && reset5h == o.reset5h
            && used7d == o.used7d && rem7d == o.rem7d && reset7d == o.reset7d
            && valid == o.valid;
    }
    bool operator!=(const ClaudeQuota &o) const { return !(*this == o); }

    // 5 or 7 for a window name, 0 for anything else. The digit must stand on
    // its own: the 5 in "opus 4.5" or "15m" does not name a window.
    static int windowKind(const QString &name) {
        static const QRegularExpression digit(QStringLiteral("(?<![0-9.])([57])(?![0-9.])"));
        const auto match = digit.match(name);
        return match.hasMatch() ? match.captured(1).toInt() : 0;
    }
    static ClaudeQuota parse(const QByteArray &json) {
        QJsonObject chosen;
        for (const auto &value : QJsonDocument::fromJson(json).object().value(QStringLiteral("data")).toArray()) {
            const auto item = value.toObject();
            if (item.value(QStringLiteral("provider")).toString() == QLatin1String("claude")) { chosen = item; break; }
            if (chosen.isEmpty() && item.value(QStringLiteral("windows")).isArray()) chosen = item;
        }
        ClaudeQuota q;
        QString name5h, name7d;
        for (const auto &value : chosen.value(QStringLiteral("windows")).toArray()) {
            const auto window = value.toObject();
            const QString name = window.value(QStringLiteral("name")).toString();
            const int kind = windowKind(name);
            if (!kind) continue;
            // Extra windows such as "7d opus" qualify the plain name. Keep the
            // shortest one, whatever order the service returns them in.
            QString &best = kind == 5 ? name5h : name7d;
            if (!best.isEmpty() && best.size() <= name.size()) continue;
            best = name;
            const int used = qRound(window.value(QStringLiteral("used")).toDouble(-1));
            const int rem = qRound(window.value(QStringLiteral("remaining")).toDouble(-1));
            const auto reset = QDateTime::fromString(window.value(QStringLiteral("resetsAt")).toString(), Qt::ISODate).toLocalTime();
            if (kind == 5) {
                q.used5h = used; q.rem5h = rem;
                q.reset5h = reset.isValid() ? reset.toString(QStringLiteral("HH:mm")) : QString();
            } else {
                q.used7d = used; q.rem7d = rem;
                q.reset7d = reset.isValid() ? reset.toString(QStringLiteral("MM-dd HH:mm")) : QString();
            }
        }
        q.valid = q.used5h >= 0 || q.rem5h >= 0 || q.used7d >= 0 || q.rem7d >= 0;
        return q;
    }
};
