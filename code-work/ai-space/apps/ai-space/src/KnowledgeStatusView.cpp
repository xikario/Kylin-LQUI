#include "KnowledgeStatusView.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLocale>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

namespace
{
QString number(double value)
{
    return QLocale(QLocale::English, QLocale::UnitedStates).toString(qint64(value));
}

QString stageName(const QString &stage)
{
    if (stage == QLatin1String("manifest"))
        return QStringLiteral("① 全量扫描");
    if (stage == QLatin1String("text"))
        return QStringLiteral("② 文本建库");
    if (stage == QLatin1String("ocr"))
        return QStringLiteral("③ OCR 补全");
    if (stage == QLatin1String("cloud-ocr"))
        return QStringLiteral("③ 云端 OCR 加速");
    if (stage == QLatin1String("retry"))
        return QStringLiteral("失败项重试");
    return QStringLiteral("库文件操作");
}

QString dateText(const QString &text)
{
    const auto date = QDateTime::fromString(text, Qt::ISODate);
    return date.isValid() ? date.toLocalTime().toString("MM-dd HH:mm") : text;
}

QFrame *makeDivider(bool light)
{
    auto *line = new QFrame;
    line->setFrameShape(QFrame::HLine);
    line->setFixedHeight(1);
    line->setStyleSheet(
        QStringLiteral("background:%1;border:0;").arg(light ? "#e8ecf4" : "#2b3547"));
    return line;
}
} // namespace

QLabel *KnowledgeStatusView::label(const QString &key, const QString &role)
{
    auto *result = new QLabel;
    result->setObjectName(QStringLiteral("knowledgeStatus_") + key);
    result->setProperty("role", role);
    result->setTextFormat(Qt::PlainText);
    result->setWordWrap(true);
    result->setTextInteractionFlags(Qt::TextSelectableByMouse);
    result->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_labels.insert(key, result);
    return result;
}

QWidget *KnowledgeStatusView::card(const QString &title, QVBoxLayout **layout)
{
    auto *frame = new QFrame;
    frame->setProperty("statusCard", true);
    *layout = new QVBoxLayout(frame);
    (*layout)->setContentsMargins(18, 14, 18, 14);
    (*layout)->setSpacing(10);
    if (!title.isEmpty()) {
        auto *heading = new QLabel(title);
        heading->setProperty("role", "title");
        (*layout)->addWidget(heading);
    }
    return frame;
}

QWidget *KnowledgeStatusView::disclosure(const QString &title, QWidget *content)
{
    auto *container = new QWidget;
    auto *layout = new QVBoxLayout(container);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    auto *button = new QToolButton;
    button->setText(title);
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    button->setArrowType(Qt::RightArrow);
    button->setCheckable(true);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    auto *reveal = new QWidget;
    auto *revealLayout = new QVBoxLayout(reveal);
    revealLayout->setContentsMargins(0, 0, 0, 0);
    revealLayout->addWidget(content);
    reveal->hide();
    connect(button, &QToolButton::toggled, reveal, [button, reveal](bool expanded) {
        button->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow);
        reveal->setVisible(expanded);
    });
    layout->addWidget(button);
    layout->addWidget(reveal);
    return container;
}

KnowledgeStatusView::KnowledgeStatusView(bool light, QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("knowledgeStatusDetails"));
    const QString style =
        QStringLiteral(
            "QWidget#knowledgeStatusDetails{background:%1;color:%2;}"
            "QFrame[statusCard=true]{background:%3;border:1px solid %4;border-radius:12px;}"
            "QLabel{background:transparent;color:%2;border:0;}"
            "QLabel[role=secondary]{color:%5;font-size:12px;}"
            "QLabel[role=title]{font-size:14px;font-weight:600;}"
            "QLabel[role=metric]{font-size:26px;font-weight:700;}"
            "QLabel[role=accent]{font-size:18px;font-weight:700;color:%6;}"
            "QLabel[role=ok]{font-size:18px;font-weight:700;color:%7;}"
            "QLabel[role=warning]{font-size:16px;font-weight:700;color:%8;}")
            .arg(light ? "#f3f5fa" : "#141923", light ? "#192337" : "#edf1fa",
                 light ? "#ffffff" : "#1d2533", light ? "#e1e6ef" : "#303c50",
                 light ? "#526078" : "#a9b6cb", light ? "#6750c6" : "#b6a4ff",
                 light ? "#1f7a4c" : "#5fd49a", light ? "#ad6510" : "#f3bf73") +
        QStringLiteral("QLabel[role=badge]{color:%1;font-weight:600;font-size:12px;}"
                       "QLabel[role=chip]{color:%2;font-size:12px;font-weight:600;}"
                       "QToolButton{border:0;background:transparent;color:%3;padding:4px "
                       "0;text-align:left;font-size:12px;}"
                       "QToolButton:hover{color:%1;}"
                       "QProgressBar{border:0;border-radius:3px;background:%4;height:6px;}"
                       "QProgressBar::chunk{background:%1;border-radius:3px;}")
            .arg(light ? "#6750c6" : "#b6a4ff", light ? "#192337" : "#edf1fa",
                 light ? "#526078" : "#a9b6cb", light ? "#e1e6ef" : "#303c50");
    setStyleSheet(style);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet(
        QStringLiteral("QScrollArea,QScrollArea>QWidget>QWidget{background:transparent;}"));
    outer->addWidget(scroll);
    auto *content = new QWidget;
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 6, 0);
    layout->setSpacing(12);
    scroll->setWidget(content);
    layout->addWidget(label("message", "badge"));

    // 1. 大小与状态
    QVBoxLayout *overview = nullptr;
    auto *overviewCard = card(QString(), &overview);
    auto *overviewHead = new QHBoxLayout;
    auto *overviewTitle = label("overviewTitle", "title");
    overviewTitle->setWordWrap(false);
    overviewTitle->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    auto *lastBuildLabel = label("lastBuild", "secondary");
    lastBuildLabel->setWordWrap(false);
    lastBuildLabel->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    overviewHead->addWidget(overviewTitle, 1);
    overviewHead->addWidget(lastBuildLabel, 0, Qt::AlignRight);
    setText("overviewTitle", QStringLiteral("大小与状态"));
    overview->addLayout(overviewHead);

    auto *metricsRow = new QHBoxLayout;
    metricsRow->setSpacing(16);
    const QStringList keys{"documents", "chunks", "size"};
    const QStringList titles{QStringLiteral("入库文档（份）"), QStringLiteral("正文片段（段）"),
                             QStringLiteral("库大小（GiB）")};
    for (int i = 0; i < keys.size(); ++i) {
        auto *col = new QVBoxLayout;
        col->setSpacing(2);
        col->addWidget(label(keys[i] + "Title", "secondary"));
        setText(keys[i] + "Title", titles[i]);
        col->addWidget(label(keys[i], "metric"));
        metricsRow->addLayout(col, 1);
    }
    overview->addLayout(metricsRow);
    overview->addWidget(makeDivider(light));

    auto *stateRow = new QHBoxLayout;
    stateRow->setSpacing(14);
    const QStringList states{"complete", "partial", "no_text", "failed", "missing"};
    const QStringList names{QStringLiteral("完整"), QStringLiteral("部分"),
                            QStringLiteral("无正文"), QStringLiteral("失败"),
                            QStringLiteral("缺失")};
    for (int i = 0; i < states.size(); ++i) {
        auto *cell = new QVBoxLayout;
        cell->setSpacing(1);
        cell->addWidget(label(states[i] + "Title", "secondary"));
        setText(states[i] + "Title", names[i]);
        cell->addWidget(label(states[i], "chip"));
        stateRow->addLayout(cell, 1);
    }
    overview->addLayout(stateRow);
    layout->addWidget(overviewCard);

    // 2. 任务进度
    QVBoxLayout *task = nullptr;
    auto *taskCard = card(QString(), &task);
    auto *taskHeading = new QHBoxLayout;
    auto *taskTitle = label("taskTitle", "title");
    taskTitle->setWordWrap(false);
    taskTitle->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    auto *taskBadge = label("taskBadge", "badge");
    taskBadge->setWordWrap(false);
    taskBadge->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    taskHeading->addWidget(taskTitle, 1);
    taskHeading->addWidget(taskBadge, 0, Qt::AlignRight);
    setText("taskTitle", QStringLiteral("任务进度"));
    task->addLayout(taskHeading);
    task->addWidget(label("taskSummary", "secondary"));
    m_progress = new QProgressBar;
    m_progress->setRange(0, 1000);
    m_progress->setTextVisible(false);
    task->addWidget(m_progress);
    task->addWidget(label("taskProgress", "secondary"));
    task->addWidget(label("taskCounts", "badge"));
    task->addWidget(label("cloudOcrStats", "secondary"));
    m_liveDetails = new QWidget;
    auto *details = new QVBoxLayout(m_liveDetails);
    details->setContentsMargins(0, 0, 0, 0);
    details->setSpacing(4);
    details->addWidget(label("taskPath"));
    details->addWidget(label("taskNote"));
    task->addWidget(disclosure(QStringLiteral("查看任务明细"), m_liveDetails));
    layout->addWidget(taskCard);

    // 3. 还需要做什么
    QVBoxLayout *todo = nullptr;
    auto *todoCard = card(QStringLiteral("还需要做什么"), &todo);

    // 3.1 OCR
    auto *ocrRow = new QHBoxLayout;
    ocrRow->setSpacing(12);
    auto *ocrInfo = new QVBoxLayout;
    ocrInfo->setSpacing(3);
    ocrInfo->addWidget(label("ocrPending", "accent"));
    ocrInfo->addWidget(label("ocrUnits", "secondary"));
    ocrInfo->addWidget(label("ocrState", "badge"));
    ocrInfo->addWidget(label("ocrNote", "secondary"));
    ocrRow->addLayout(ocrInfo, 1);
    m_ocr = new QPushButton(QStringLiteral("开始 OCR"));
    m_ocr->setObjectName(QStringLiteral("knowledgeProcessOcr"));
    m_ocr->setShortcut(QKeySequence("Alt+O"));
    m_ocr->setEnabled(false);
    ocrRow->addWidget(m_ocr, 0, Qt::AlignVCenter);
    todo->addLayout(ocrRow);

    todo->addWidget(makeDivider(light));

    // 3.2 失败项
    auto *failureRow = new QHBoxLayout;
    failureRow->setSpacing(12);
    auto *failureInfo = new QVBoxLayout;
    failureInfo->setSpacing(2);
    failureInfo->addWidget(label("failurePending", "warning"));
    failureInfo->addWidget(label("ignored", "secondary"));
    failureRow->addLayout(failureInfo, 1);
    m_failures = new QPushButton(QStringLiteral("处理失败项…"));
    m_failures->setObjectName(QStringLiteral("knowledgeManageFailures"));
    m_failures->setShortcut(QKeySequence("Alt+F"));
    m_failures->setToolTip(QStringLiteral("处理失败项与已忽略项（Alt+F）"));
    failureRow->addWidget(m_failures, 0, Qt::AlignVCenter);
    todo->addLayout(failureRow);
    todo->addWidget(disclosure(QStringLiteral("查看失败示例（最多 20 项）"), label("failures")));

    todo->addWidget(makeDivider(light));

    // 3.3 失效旧路径
    auto *retainedRow = new QHBoxLayout;
    retainedRow->setSpacing(12);
    retainedRow->addWidget(label("retained", "secondary"), 1);
    m_cleanup = new QPushButton(QStringLiteral("清理旧路径…"));
    m_cleanup->setObjectName(QStringLiteral("knowledgePruneAbsent"));
    m_cleanup->setShortcut(QKeySequence("Alt+D"));
    m_cleanup->setToolTip(
        QStringLiteral("按保留天数预览清理已移走/缺失的旧路径记录，不删原文件（Alt+D）"));
    retainedRow->addWidget(m_cleanup, 0, Qt::AlignVCenter);
    todo->addLayout(retainedRow);

    layout->addWidget(todoCard);

    // 底部折叠：存储与资源参数
    QVBoxLayout *storage = nullptr;
    auto *storageCard = card(QString(), &storage);
    auto *storageDetails = new QWidget;
    auto *storageLayout = new QVBoxLayout(storageDetails);
    storageLayout->setContentsMargins(0, 0, 0, 0);
    storageLayout->setSpacing(6);
    for (const auto &key : {"database", "directory", "budget", "checkpoint", "ocrEmpty"})
        storageLayout->addWidget(label(key));
    storage->addWidget(disclosure(QStringLiteral("存储位置与资源限制"), storageDetails));
    layout->addWidget(storageCard);
    layout->addStretch();
}

void KnowledgeStatusView::setText(const QString &key, const QString &text)
{
    auto *target = m_labels.value(key);
    if (!target)
        return;
    if (target->text() != text)
        target->setText(text);
    target->setVisible(!text.isEmpty());
}

void KnowledgeStatusView::updateStatus(const QJsonObject &snapshot,
                                       const KnowledgeStatusContext &context)
{
    const bool loaded = !snapshot.isEmpty();
    for (const auto &key : {"documents", "chunks"})
        setText(key, loaded ? number(snapshot.value(key).toDouble()) : QStringLiteral("—"));
    setText("size",
            loaded ? QString::number(snapshot.value("dbBytes").toDouble() / 1073741824.0, 'f', 2)
                   : QStringLiteral("—"));

    const auto states = snapshot.value("extractionStates").toObject();
    for (const auto &key : {"complete", "partial", "no_text", "failed", "missing"})
        setText(key, loaded ? number(states.value(key).toDouble()) : QStringLiteral("—"));
    const auto lastBuild = snapshot.value("lastBuild").toString();
    setText("lastBuild", lastBuild.isEmpty()
                             ? QStringLiteral("尚未建库")
                             : QStringLiteral("最近建库 %1").arg(dateText(lastBuild)));

    // 2. 任务进度
    setText("taskBadge", context.busy ? QStringLiteral("运行中 · ") + stageName(context.stage)
                                      : QStringLiteral("空闲"));
    setText("taskSummary", context.busy                ? context.summary
                           : context.summary.isEmpty() ? QStringLiteral("当前没有运行中的任务")
                                                       : context.summary);
    const bool progressKnown =
        context.busy && (context.job.contains("processed") || context.job.contains("progress"));
    const double done =
        context.job.value(context.job.contains("processed") ? "processed" : "progress").toDouble();
    const double total = context.job.value("total").toDouble();
    m_progress->setVisible(progressKnown && total > 0);
    m_progress->setValue(total > 0 ? qBound(0, int(qMin(1.0, done / total) * 1000), 1000) : 0);

    QString progress;
    const bool cloudOcrJob = context.busy && context.job.value(QStringLiteral("task")).toString() ==
                                                 QLatin1String("cloud-ocr");
    if (cloudOcrJob && progressKnown) {
        progress =
            QStringLiteral("云端 OCR %1 / %2 页 · 已消耗 %3 tokens（输入 %4 / 输出 %5）")
                .arg(number(done), number(total),
                     number(context.job.value(QStringLiteral("totalTokens")).toDouble()),
                     number(context.job.value(QStringLiteral("promptTokens")).toDouble()),
                     number(context.job.value(QStringLiteral("completionTokens")).toDouble()));
    } else if (progressKnown) {
        progress = total > 0
                       ? QStringLiteral("清单遍历 %1 / %2 项").arg(number(done), number(total))
                       : QStringLiteral("已处理 %1 项 · 总量统计中").arg(number(done));
    }
    if (context.busy && context.started.isValid()) {
        const qint64 elapsed =
            qMax(qint64(0), context.started.secsTo(QDateTime::currentDateTime()));
        progress += QStringLiteral("%1已用时 %2 分 %3 秒")
                        .arg(progress.isEmpty() ? "" : " · ")
                        .arg(elapsed / 60)
                        .arg(elapsed % 60);
    }
    if (context.busy && (context.job.contains("currentPage") || context.job.contains("pages"))) {
        const int current = context.job.value("currentPage").toInt();
        const int pages = context.job.value("pages").toInt();
        progress += QStringLiteral("\n") +
                    (current > pages ? QStringLiteral("正在识别第 %1 页").arg(current)
                                     : QStringLiteral("当前文件已处理 %1 页").arg(pages));
    }
    if (!context.busy && !context.outcome.isEmpty() && context.summary.isEmpty())
        progress = QStringLiteral("最近任务：") + context.outcome;
    setText("taskProgress", progress);

    QStringList counts;
    if (context.busy) {
        for (const auto &entry :
             {qMakePair(QStringLiteral("updated"), QStringLiteral("更新")),
              qMakePair(QStringLiteral("reused"), QStringLiteral("复用")),
              qMakePair(QStringLiteral("retainedOcr"), QStringLiteral("保留 OCR"))})
            if (context.job.contains(entry.first))
                counts << QStringLiteral("%1 %2").arg(
                    entry.second, number(context.job.value(entry.first).toDouble()));
    }
    setText("taskCounts", counts.join(QStringLiteral(" · ")));
    setText("cloudOcrStats", context.cloudOcrSummary);

    const auto path = context.job.value("path").toString();
    setText("taskPath", context.busy && !path.isEmpty() ? QStringLiteral("当前文件：") + path
                                                        : QStringLiteral("当前无正在处理的文件"));
    QString note;
    if (context.busy && context.job.contains("blocks"))
        note = QStringLiteral("当前文件已提取 %1 个文本块。")
                   .arg(number(context.job.value("blocks").toDouble()));
    setText("taskNote", note);

    // 3.1 还需要做什么 -> OCR 结论
    const auto pending = snapshot.value("ocrPending").toObject();
    const bool known =
        loaded && pending.contains("documents") && pending.value("complete").toBool(true);
    const bool personal = !snapshot.value("path").toString().isEmpty() &&
                          snapshot.value("manifest").toObject().value("format").toString() ==
                              QLatin1String("legacy-sqlite");
    const bool blocked = context.busy || context.ocrActionBlocked;

    const double rawDocs = pending.value("documents").toDouble();
    const double rawPdfPages = pending.value("pdfPages").toDouble();
    const double rawImages = pending.value("images").toDouble();
    const double actionableDocs = pending.contains("actionableDocuments")
                                      ? pending.value("actionableDocuments").toDouble()
                                      : rawDocs;
    const double actionablePages = pending.contains("actionablePdfPages")
                                       ? pending.value("actionablePdfPages").toDouble()
                                       : rawPdfPages;
    const double actionableImages = pending.contains("actionableImages")
                                        ? pending.value("actionableImages").toDouble()
                                        : rawImages;
    const double smallSkipped = pending.value("smallSkippedImages").toDouble();
    const int minKiB = qMax(0, pending.value("ocrMinBytes").toInt() / 1024);
    const QString ocrMode = pending.value("ocrMode").toString();

    const bool needOcr = !known || actionableDocs > 0;
    m_ocr->setEnabled(personal && !blocked && needOcr);
    m_ocr->setText(blocked                        ? QStringLiteral("运行中")
                   : known && actionableDocs == 0 ? QStringLiteral("无需处理")
                                                  : QStringLiteral("开始 OCR"));
    m_ocr->setToolTip(!loaded     ? QStringLiteral("正在读取库统计")
                      : !personal ? QStringLiteral("仅支持当前个人库")
                      : blocked   ? QStringLiteral("请等待当前任务结束")
                      : known && actionableDocs == 0
                          ? QStringLiteral("当前规则下没有需要 OCR 的文档")
                          : QStringLiteral("开始 OCR 补全（Alt+O）"));

    auto *ocrPendingLabel = m_labels.value("ocrPending");
    if (ocrPendingLabel) {
        const QString nextRole =
            (known && actionableDocs == 0) ? QStringLiteral("ok") : QStringLiteral("accent");
        if (ocrPendingLabel->property("role").toString() != nextRole) {
            ocrPendingLabel->setProperty("role", nextRole);
            ocrPendingLabel->style()->unpolish(ocrPendingLabel);
            ocrPendingLabel->style()->polish(ocrPendingLabel);
        }
    }
    setText("ocrPending", !known ? QStringLiteral("待统计")
                          : actionableDocs == 0
                              ? QStringLiteral("无需 OCR（已完成）")
                              : QStringLiteral("还需 OCR：%1 份文档").arg(number(actionableDocs)));

    QString unitsText;
    if (!known) {
        unitsText = QStringLiteral("待统计");
    } else if (actionableDocs == 0) {
        QStringList reasons;
        if (smallSkipped > 0 && minKiB > 0)
            reasons << QStringLiteral("%1 张 <%2 KB 小图已按设置跳过")
                           .arg(number(smallSkipped))
                           .arg(minKiB);
        if (ocrMode == QLatin1String("pending-pdfs") && rawImages > 0)
            reasons << QStringLiteral("%1 张图片未纳入「仅扫描 PDF」范围").arg(number(rawImages));
        unitsText = reasons.isEmpty() ? QStringLiteral("扫描 PDF 与图片均已全部识别完成")
                                      : QStringLiteral("当前规则下已全部完成 · ") +
                                            reasons.join(QStringLiteral("；"));
    } else {
        unitsText = QStringLiteral("PDF %1 页 · 图片 %2 张")
                        .arg(number(actionablePages), number(actionableImages));
        if (smallSkipped > 0 && minKiB > 0)
            unitsText += QStringLiteral("（另有 %1 张 <%2 KB 小图已跳过）")
                             .arg(number(smallSkipped))
                             .arg(minKiB);
        else if (ocrMode == QLatin1String("pending-pdfs") && rawImages > 0)
            unitsText += QStringLiteral("（另有 %1 张图片未纳入范围）").arg(number(rawImages));
    }
    setText("ocrUnits", unitsText);

    setText("ocrState",
            context.busy && context.stage == "cloud-ocr" ? QStringLiteral("正在云端 OCR 加速中…")
            : context.busy && context.stage == "ocr" ? QStringLiteral("正在本地 OCR 补全中…")
            : context.busy && context.stage == "retry" && context.retryOcr
                ? QStringLiteral("正在重试补全 OCR…")
                : QString());
    setText("ocrNote", known ? QString()
                       : loaded ? QStringLiteral("旧库索引未升级，点一次建库或 OCR 即可统计")
                                : QStringLiteral("正在读取库统计…"));

    // 3.2 失败项
    const double failCount = snapshot.value("failurePending").toDouble();
    const double ignoredCount = snapshot.value("ignoredDocuments").toDouble();
    setText("failurePending", !loaded ? QStringLiteral("—")
                              : failCount == 0
                                  ? QStringLiteral("无失败项")
                                  : QStringLiteral("%1 项提取失败待处理").arg(number(failCount)));
    setText("ignored", !loaded            ? QString()
                       : ignoredCount > 0 ? QStringLiteral("已忽略 %1 项").arg(number(ignoredCount))
                                          : QString());
    QStringList failures;
    for (const auto &item : snapshot.value("failures").toArray()) {
        const auto row = item.toObject();
        failures << QStringLiteral("• %1\n  %2")
                        .arg(row.value("name").toString(), row.value("reason").toString());
    }
    setText("failures", failures.isEmpty() ? QStringLiteral("暂无记录") : failures.join("\n\n"));

    // 3.3 失效旧路径
    const double absentCount = snapshot.value("retainedAbsent").toDouble();
    setText("retained", !loaded ? QStringLiteral("失效旧路径：读取中…")
                        : absentCount == 0
                            ? QStringLiteral("无失效旧路径记录")
                            : QStringLiteral("%1 份已移走/缺失的旧路径记录（可清理，不删原文件）")
                                  .arg(number(absentCount)));

    // 底部折叠
    setText("database", QStringLiteral("当前个人库：") + context.currentDatabase);
    setText("directory", QStringLiteral("新建库位置：") + context.newDirectory);
    setText("budget",
            QStringLiteral("磁盘保留 ≥%1 GiB · 单库上限 %2 GiB · 本地 OCR 单核 ≤%3% / 内存 ≤%4 MiB")
                .arg(context.reserveGiB)
                .arg(context.quotaGiB)
                .arg(context.cpuPercent)
                .arg(context.memoryMiB));
    const auto checkpoint = snapshot.value("checkpoint").toObject();
    setText("checkpoint", checkpoint.isEmpty()
                              ? QString()
                              : QStringLiteral("最近检查点：%1 · %2")
                                    .arg(stageName(checkpoint.value("stage").toString()),
                                         dateText(checkpoint.value("completed_at").toString())));
    setText("ocrEmpty", known ? QStringLiteral("无文字内容统计：PDF %1 页 · 图片 %2 张")
                                    .arg(number(pending.value("emptyOcrPages").toDouble()),
                                         number(pending.value("imagesWithoutText").toDouble()))
                              : QString());
    setText("message", context.message);
}
