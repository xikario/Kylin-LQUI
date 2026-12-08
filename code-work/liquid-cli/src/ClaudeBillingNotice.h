#pragma once
#include <QRegularExpression>
#include <QString>

namespace ClaudeBillingNotice {
inline const QString footnote = QStringLiteral("当前网关的自动审批检查仍按原规则计费。");

// Older station versions stored the adapter's Markdown fallback inline.
// Match the complete SDK paragraph, including its boundaries and documentation URL.
inline int footerStart(const QString &text) {
    static const QString start = QStringLiteral(
        "\n\n> **Warning:** We're changing auto mode to no longer charge for classifier requests in Claude Code. "
        "However, this session isn't eligible because your requests go through ");
    static const QString end = QStringLiteral(
        ", which isn't compatible with this update. Auto mode works for now, and its classifier requests are billed as before. "
        "An upcoming release removes this fallback. In sessions like this one, each checked action will then be asked about or denied. "
        "To fix it and access the new version of auto mode, ask your gateway to implement: "
        "https://code.claude.com/docs/en/auto-mode-classifier-billing\n\n");
    const int at = text.lastIndexOf(start);
    if (at < 0 || !text.endsWith(end)) return -1;
    const int hostStart = at + start.size();
    const int hostLength = text.size() - end.size() - hostStart;
    if (hostLength <= 0 || hostLength > 255) return -1;
    static const QRegularExpression host(QStringLiteral(R"(\A[a-zA-Z0-9.:_\[\]-]+\z)"));
    return host.match(text.mid(hostStart, hostLength)).hasMatch() ? at : -1;
}
}
