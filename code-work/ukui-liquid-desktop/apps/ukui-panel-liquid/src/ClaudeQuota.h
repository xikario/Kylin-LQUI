#pragma once
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

struct ClaudeQuota {
    int used5h = -1, rem5h = -1;
    QDateTime reset5hAt;
    int used7d = -1, rem7d = -1;
    QDateTime reset7dAt;
    bool valid = false;
    bool operator==(const ClaudeQuota &o) const {
        return used5h == o.used5h && rem5h == o.rem5h && reset5hAt == o.reset5hAt
            && used7d == o.used7d && rem7d == o.rem7d && reset7dAt == o.reset7dAt
            && valid == o.valid;
    }
    bool operator!=(const ClaudeQuota &o) const { return !(*this == o); }

    static QDateTime parseResetUtc(const QString &raw) {
        const QString trimmed = raw.trimmed();
        if (trimmed.isEmpty()) return {};
        const int sep = trimmed.indexOf(QLatin1Char('T')) >= 0
            ? trimmed.indexOf(QLatin1Char('T'))
            : (trimmed.indexOf(QLatin1Char('t')) >= 0 ? trimmed.indexOf(QLatin1Char('t')) : trimmed.indexOf(QLatin1Char(' ')));
        bool hasZone = false;
        if (sep >= 0) {
            const QString timePart = trimmed.mid(sep + 1);
            hasZone = timePart.endsWith(QLatin1Char('Z'), Qt::CaseInsensitive)
                || timePart.contains(QLatin1Char('+'))
                || timePart.contains(QLatin1Char('-'));
        }
        QDateTime dt = QDateTime::fromString(trimmed, Qt::ISODateWithMs);
        if (!dt.isValid()) dt = QDateTime::fromString(trimmed, Qt::ISODate);
        if (!dt.isValid()) return {};
        if (!hasZone) {
            // Naive ISO timestamps are interpreted as UTC rather than local time.
            dt.setTimeSpec(Qt::UTC);
        } else {
            dt = dt.toUTC();
        }
        return QDateTime::fromSecsSinceEpoch(dt.toSecsSinceEpoch(), Qt::UTC);
    }

    static QString countdown(const QDateTime &at, const QDateTime &now = QDateTime::currentDateTimeUtc()) {
        if (!at.isValid() || !now.isValid()) return {};
        const qint64 secs = now.toUTC().secsTo(at.toUTC());
        if (secs <= 0) return QStringLiteral("待刷新");
        if (secs < 3600) return QStringLiteral("%1分").arg(qMax<qint64>(1, secs / 60));
        const qint64 totalHours = secs / 3600;
        if (secs < 86400) return QStringLiteral("%1小时").arg(totalHours);
        const qint64 days = totalHours / 24;
        const qint64 hours = totalHours % 24;
        return hours > 0
            ? QStringLiteral("%1天%2小时").arg(days).arg(hours)
            : QStringLiteral("%1天").arg(days);
    }

    QString formatMenuHeader(int r5, int r7, const QDateTime &now = QDateTime::currentDateTimeUtc()) const {
        if (!valid || (r5 < 0 && r7 < 0))
            return QStringLiteral("Claude 用量：暂无数据");
        QStringList parts;
        if (r5 >= 0) {
            QString p5 = QStringLiteral("5h 剩 %1%").arg(r5);
            const QString cd5 = countdown(reset5hAt, now);
            if (!cd5.isEmpty()) p5 += QStringLiteral(" (%1)").arg(cd5);
            parts << p5;
        }
        if (r7 >= 0) {
            QString p7 = QStringLiteral("7d 剩 %1%").arg(r7);
            const QString cd7 = countdown(reset7dAt, now);
            if (!cd7.isEmpty()) p7 += QStringLiteral(" (%1)").arg(cd7);
            parts << p7;
        }
        return parts.join(QStringLiteral(" · "));
    }

    QString formatAccessible(int r5, int r7) const {
        if (!valid || (r5 < 0 && r7 < 0))
            return QStringLiteral("Claude 用量：暂无数据");
        QStringList parts;
        if (r5 >= 0) {
            QString p5 = QStringLiteral("5h 剩 %1%").arg(r5);
            if (reset5hAt.isValid())
                p5 += QStringLiteral(" (%1)").arg(reset5hAt.toLocalTime().toString(QStringLiteral("HH:mm")));
            parts << p5;
        }
        if (r7 >= 0) {
            QString p7 = QStringLiteral("7d 剩 %1%").arg(r7);
            if (reset7dAt.isValid())
                p7 += QStringLiteral(" (%1)").arg(reset7dAt.toLocalTime().toString(QStringLiteral("MM-dd HH:mm")));
            parts << p7;
        }
        return parts.join(QStringLiteral(" · "));
    }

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
            const QDateTime resetUtc = parseResetUtc(window.value(QStringLiteral("resetsAt")).toString());
            if (kind == 5) {
                q.used5h = used; q.rem5h = rem;
                q.reset5hAt = resetUtc;
            } else {
                q.used7d = used; q.rem7d = rem;
                q.reset7dAt = resetUtc;
            }
        }
        q.valid = q.used5h >= 0 || q.rem5h >= 0 || q.used7d >= 0 || q.rem7d >= 0;
        return q;
    }
};
