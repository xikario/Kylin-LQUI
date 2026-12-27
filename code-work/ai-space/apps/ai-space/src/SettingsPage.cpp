#include "SkillExport.h"
#include "BackgroundTask.h"
#include "SmartSpaceWidget.h"
#include "SettingsBridge.h"
#include "SpacePresentation.h"
#include "SpaceFormats.h"
#include "UiMessages.h"
#include <QPaintEvent>
#include <QDBusPendingCall>
#include <QProcessEnvironment>
#include <QAction>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QCursor>
#include <QDateTime>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDesktopServices>
#include <QDrag>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFrame>
#include <QElapsedTimer>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHash>
#include <QHelpEvent>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLinearGradient>
#include <QListView>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QMoveEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QPointer>
#include <QRegularExpression>
#include <QRegion>
#include <QSaveFile>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QSettings>
#include <QSet>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QFocusEvent>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QTabWidget>
#include <QTextBrowser>
#include <QUrl>
#include <QVBoxLayout>
#include <QtEndian>
#include <QtDBus/QDBusInterface>
#include <QtDBus/QDBusConnection>
#include <QtMath>
#include <QtDBus/QDBusInterface>
#include <QtDBus/QDBusConnection>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QSaveFile>
#include <algorithm>
using namespace AiSpaceUi;
void SmartSpaceWidget::showSettingsDialog()
{
    if (LquiSettings::open("space:general"))
        return;
    setSettingsViewVisible(true);
}

QWidget *SmartSpaceWidget::createSettingsPage(QWidget *parent)
{
    auto *form = new QWidget(parent);
    form->setObjectName(QStringLiteral("smartSettingsPage"));
    QWidget &dialog = *form;
    connect(this, &QObject::destroyed, form, &QObject::deleteLater);
    dialog.setWindowTitle(QStringLiteral("AI空间设置"));
    QColor buttonHover = m_accentColor;
    buttonHover.setAlpha(28);
    QColor accentSoft = m_accentColor;
    accentSoft.setAlpha(m_themeMode == 2 ? 26 : 48);
    const QColor field = m_themeMode == 2 ? QColor(255, 255, 255, 58) : QColor(15, 23, 42, 58);
    dialog.setStyleSheet(QStringLiteral(R"(
        QWidget#smartSettingsPage { background: transparent; color: %1; }
        QLabel#settingsPageTitle { color: %1; font-size: 18px; font-weight: 700; }
        QLabel[settingsSubtitle="true"] { color: %3; font-size: 12px; }
        QLabel[settingsHint="true"] { color: %3; background: %8;
                                      border: 1px solid %2; border-radius: 10px;
                                      padding: 10px 12px; }
        QTabWidget::pane { background: %5; border: 1px solid %2;
                           border-radius: 14px; top: 10px; }
        QTabWidget::tab-bar { left: 0px; }
        QTabBar { background: transparent; }
        QTabBar::tab { color: %3; background: transparent; padding: 7px 16px;
                       margin-right: 6px; border: 1px solid transparent;
                       border-radius: 16px; font-weight: 500; }
        QTabBar::tab:hover { color: %1; background: %4; }
        QTabBar::tab:selected { color: %6; background: %7; border-color: %7;
                                font-weight: 600; }
        QScrollArea#settingsPageScroll, QWidget#settingsPage {
            background: transparent; border: none;
        }
        QLabel[settingsSectionTitle="true"] { color: %1; font-size: 14px; font-weight: 600; }
        QListWidget { background: %8; border: 1px solid %2; border-radius: 10px;
                      padding: 4px; }
        QPushButton { color: %1; background: %5; border: 1px solid %2;
                      border-radius: 9px; padding: 7px 15px; }
        QPushButton[settingsGroupAction="true"] {
            padding: 4px 12px; min-height: 22px;
        }
        QPushButton:hover { background: %4; border-color: %9; }
        QPushButton#primarySettingsButton { color: white; background: #4f46e5;
                                            border-color: #4f46e5; font-weight: 600;
                                            padding: 8px 20px; }
        QPushButton#primarySettingsButton:hover { background: #4338ca; border-color: #4338ca; }
        QPushButton#settingsBackButton { padding: 8px 16px; }
        QCheckBox, QLabel { color: %1; }
        QCheckBox { spacing: 8px; }
        QLineEdit, QComboBox, QSpinBox, QPlainTextEdit { background: %8; }
        QToolButton[themeCard="true"] {
            color: %1; background: %8; border: 2px solid %2; border-radius: 14px;
            padding: 10px; font-weight: 600;
        }
        QToolButton[themeCard="true"]:hover { border-color: %6; }
        QToolButton[themeCard="true"]:checked { border-color: %6; background: %7; }
    )")
                             .arg(cssColor(m_textColor), cssColor(m_borderColor),
                                  cssColor(m_mutedColor), cssColor(buttonHover),
                                  cssColor(m_cardColor), cssColor(m_accentColor),
                                  cssColor(accentSoft), cssColor(field))
                             .arg(cssColor(m_accentColor.darker(112))));
    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(22, 16, 22, 16);
    layout->setSpacing(10);
    auto *pageHeader = new QHBoxLayout;
    pageHeader->setSpacing(10);
    auto *titleColumn = new QVBoxLayout;
    titleColumn->setSpacing(2);
    auto *pageTitle = new QLabel(QStringLiteral("偏好设置"), &dialog);
    pageTitle->setObjectName(QStringLiteral("settingsPageTitle"));
    titleColumn->addWidget(pageTitle);
    auto *settingsSubtitle = new QLabel(
        QStringLiteral("索引范围、更新策略、外观和本地 Skill 配置均保存在本机"), &dialog);
    settingsSubtitle->setProperty("settingsSubtitle", true);
    titleColumn->addWidget(settingsSubtitle);
    pageHeader->addLayout(titleColumn, 1);
    auto *backButton = new QPushButton(QStringLiteral("返回检索"), &dialog);
    backButton->setObjectName(QStringLiteral("settingsBackButton"));
    backButton->setCursor(Qt::PointingHandCursor);
    auto *saveButton = new QPushButton(QStringLiteral("保存设置"), &dialog);
    saveButton->setObjectName(QStringLiteral("primarySettingsButton"));
    saveButton->setCursor(Qt::PointingHandCursor);
    saveButton->setMinimumWidth(104);
    pageHeader->addWidget(backButton, 0, Qt::AlignVCenter);
    if (LquiSettings::buildingForm())
        backButton->hide();
    pageHeader->addWidget(saveButton, 0, Qt::AlignVCenter);
    layout->addLayout(pageHeader);
    connect(backButton, &QPushButton::clicked, this,
            [this] { QTimer::singleShot(0, this, [this] { setSettingsViewVisible(false); }); });
    auto *tabs = new QTabWidget(&dialog);
    tabs->setDocumentMode(false);
    tabs->tabBar()->setDrawBase(false);
    tabs->tabBar()->setExpanding(false);
    tabs->tabBar()->setCursor(Qt::PointingHandCursor);
    layout->addWidget(tabs, 1);

    auto *indexTab = new QScrollArea(tabs);
    indexTab->setObjectName(QStringLiteral("settingsPageScroll"));
    indexTab->setWidgetResizable(true);
    indexTab->setFrameShape(QFrame::NoFrame);
    indexTab->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *indexPage = new QWidget(indexTab);
    indexPage->setObjectName(QStringLiteral("settingsPage"));
    indexPage->setMinimumHeight(570);
    auto *indexLayout = new QVBoxLayout(indexPage);
    indexLayout->setContentsMargins(12, 12, 12, 12);
    indexLayout->setSpacing(8);
    // Create each section heading before its buttons: the settings bridge
    // exports widgets in creation order, so buttons created first were shown
    // under the previous section (and pinned to the page top).
    auto *rootHeadingRow = new QHBoxLayout;
    rootHeadingRow->setContentsMargins(0, 0, 0, 0);
    rootHeadingRow->setSpacing(6);
    auto *rootHeading = new QLabel(QStringLiteral("索引目录"), indexPage);
    rootHeading->setProperty("settingsSectionTitle", true);
    auto *addRoot = new QPushButton(QStringLiteral("添加…"), indexPage);
    auto *removeRoot = new QPushButton(QStringLiteral("移除"), indexPage);
    addRoot->setProperty("settingsGroupAction", true);
    removeRoot->setProperty("settingsGroupAction", true);
    rootHeadingRow->addWidget(rootHeading);
    rootHeadingRow->addStretch(1);
    rootHeadingRow->addWidget(addRoot);
    rootHeadingRow->addWidget(removeRoot);
    indexLayout->addLayout(rootHeadingRow);
    auto *rootDescription = new QLabel(
        QStringLiteral("只选择需要搜索的目录；范围越精确，索引越快、资源越低。"), indexPage);
    rootDescription->setProperty("settingsSubtitle", true);
    indexLayout->addWidget(rootDescription);
    auto *rootList = new QListWidget(indexPage);
    rootList->setAccessibleName("索引目录");
    rootList->addItems(m_roots);
    rootList->setFixedHeight(82);
    indexLayout->addWidget(rootList);

    auto *excludeHeadingRow = new QHBoxLayout;
    excludeHeadingRow->setContentsMargins(0, 0, 0, 0);
    excludeHeadingRow->setSpacing(6);
    auto *excludeHeading = new QLabel(QStringLiteral("排除文件夹（不进入索引）"), indexPage);
    excludeHeading->setProperty("settingsSectionTitle", true);
    auto *addExclude = new QPushButton(QStringLiteral("添加排除…"), indexPage);
    auto *restoreExclude = new QPushButton(QStringLiteral("恢复索引"), indexPage);
    addExclude->setProperty("settingsGroupAction", true);
    restoreExclude->setProperty("settingsGroupAction", true);
    excludeHeadingRow->addWidget(excludeHeading);
    excludeHeadingRow->addStretch(1);
    excludeHeadingRow->addWidget(addExclude);
    excludeHeadingRow->addWidget(restoreExclude);
    indexLayout->addLayout(excludeHeadingRow);
    auto *excludeList = new QListWidget(indexPage);
    excludeList->setAccessibleName("排除目录");
    excludeList->addItems(m_excludedFolders);
    excludeList->setFixedHeight(66);
    excludeList->setToolTip(QStringLiteral("增量、快速全量和 OCR 补全都会跳过这些文件夹及子项"));
    indexLayout->addWidget(excludeList);
    auto *hiddenHeadingRow = new QHBoxLayout;
    hiddenHeadingRow->setContentsMargins(0, 0, 0, 0);
    hiddenHeadingRow->setSpacing(6);
    auto *hiddenHeading = new QLabel(QStringLiteral("左栏隐藏文件夹（仍可搜索）"), indexPage);
    hiddenHeading->setProperty("settingsSectionTitle", true);
    auto *restoreHidden = new QPushButton(QStringLiteral("恢复显示"), indexPage);
    restoreHidden->setProperty("settingsGroupAction", true);
    hiddenHeadingRow->addWidget(hiddenHeading);
    hiddenHeadingRow->addStretch(1);
    hiddenHeadingRow->addWidget(restoreHidden);
    indexLayout->addLayout(hiddenHeadingRow);
    auto *hiddenList = new QListWidget(indexPage);
    hiddenList->setAccessibleName("隐藏目录");
    hiddenList->addItems(m_hiddenFolders);
    hiddenList->setFixedHeight(54);
    indexLayout->addWidget(hiddenList);
    auto *resourceHint = new QLabel(QStringLiteral("文本与OCR资源设置请使用分阶段建库向导。①扫描不"
                                                   "提取正文；②提取文本；③按CPU和内存限额补OCR。"),
                                    indexPage);
    resourceHint->setWordWrap(true);
    resourceHint->setProperty("settingsHint", true);
    indexLayout->addWidget(resourceHint);
    indexLayout->addStretch(1);
    indexTab->setWidget(indexPage);
    tabs->addTab(indexTab, QStringLiteral("索引范围"));

    auto *formatTab = new QWidget(tabs);
    auto *formatLayout = new QVBoxLayout(formatTab);
    formatLayout->setContentsMargins(14, 14, 14, 14);
    formatLayout->setSpacing(8);
    auto formatItemText = [](QListWidgetItem *item) {
        const QString label = item->data(Qt::UserRole + 1).toString();
        return QStringLiteral("%1  %2").arg(
            item->checkState() == Qt::Checked ? QStringLiteral("✔") : QStringLiteral("○"), label);
    };
    auto createFormatList = [&formatTab, formatItemText](const QStringList &selected) {
        auto *list = new QListWidget(formatTab);
        list->setAccessibleName("文件格式");
        list->setViewMode(QListView::IconMode);
        list->setResizeMode(QListView::Adjust);
        list->setMovement(QListView::Static);
        list->setWrapping(true);
        list->setGridSize(QSize(138, 31));
        list->setSpacing(2);
        const bool all = selected.isEmpty();
        for (const FormatOption &option : formatOptions()) {
            const QString id = QString::fromLatin1(option.id);
            const QString label =
                id == QLatin1String("__other__")
                    ? QString::fromUtf8(option.label)
                    : QStringLiteral("%1  .%2").arg(QString::fromLatin1(option.label), id);
            auto *item = new QListWidgetItem(list);
            item->setData(Qt::UserRole, id);
            item->setData(Qt::UserRole + 1, label);
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            item->setCheckState(all || selected.contains(id) ? Qt::Checked : Qt::Unchecked);
            item->setText(formatItemText(item));
        }
        QObject::connect(list, &QListWidget::itemChanged, list,
                         [formatItemText](QListWidgetItem *item) {
                             const QString text = formatItemText(item);
                             if (item->text() != text)
                                 item->setText(text);
                         });
        QObject::connect(list, &QListWidget::itemPressed, list, [](QListWidgetItem *item) {
            if (!item)
                return;
            item->setCheckState(item->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
        });
        return list;
    };
    auto *indexFormatHeading = new QLabel(QStringLiteral("索引格式白名单"), formatTab);
    indexFormatHeading->setStyleSheet(QStringLiteral("font-weight: 600;"));
    formatLayout->addWidget(indexFormatHeading);
    auto *indexFormatHint =
        new QLabel(QStringLiteral("只有勾选的文件才会进入索引；文件夹本身始终保留以支持向下钻取。"),
                   formatTab);
    indexFormatHint->setProperty("settingsSubtitle", true);
    indexFormatHint->setWordWrap(true);
    formatLayout->addWidget(indexFormatHint);
    auto *indexFormatList = createFormatList(m_indexedExtensions);
    indexFormatList->setMinimumHeight(125);
    indexFormatList->setMaximumHeight(145);
    formatLayout->addWidget(indexFormatList, 1);
    auto *indexFormatButtons = new QHBoxLayout;
    auto *indexSelectAll = new QPushButton(QStringLiteral("全选"), formatTab);
    auto *indexSelectCommon = new QPushButton(QStringLiteral("仅常用办公格式"), formatTab);
    auto *indexClear = new QPushButton(QStringLiteral("清空"), formatTab);
    indexFormatButtons->addWidget(indexSelectAll);
    indexFormatButtons->addWidget(indexSelectCommon);
    indexFormatButtons->addWidget(indexClear);
    indexFormatButtons->addStretch(1);
    formatLayout->addLayout(indexFormatButtons);

    auto *visibleFormatHeading = new QLabel(QStringLiteral("匹配文件显示格式"), formatTab);
    visibleFormatHeading->setStyleSheet(QStringLiteral("font-weight: 600;"));
    formatLayout->addWidget(visibleFormatHeading);
    auto *visibleFormatHint =
        new QLabel(QStringLiteral("仅控制右侧匹配文件的显示范围，不会删除已有索引。"), formatTab);
    visibleFormatHint->setProperty("settingsSubtitle", true);
    visibleFormatHint->setWordWrap(true);
    formatLayout->addWidget(visibleFormatHint);
    auto *visibleFormatList = createFormatList(m_visibleExtensions);
    visibleFormatList->setMinimumHeight(115);
    visibleFormatList->setMaximumHeight(135);
    formatLayout->addWidget(visibleFormatList, 1);
    auto *visibleFormatButtons = new QHBoxLayout;
    auto *visibleSelectAll = new QPushButton(QStringLiteral("全选"), formatTab);
    auto *visibleSelectIndexed = new QPushButton(QStringLiteral("与索引格式同步"), formatTab);
    auto *visibleClear = new QPushButton(QStringLiteral("清空"), formatTab);
    visibleFormatButtons->addWidget(visibleSelectAll);
    visibleFormatButtons->addWidget(visibleSelectIndexed);
    visibleFormatButtons->addWidget(visibleClear);
    visibleFormatButtons->addStretch(1);
    formatLayout->addLayout(visibleFormatButtons);
    tabs->addTab(formatTab, QStringLiteral("文件格式"));

    auto *updateTab = new QWidget(tabs);
    auto *updateLayout = new QVBoxLayout(updateTab);
    updateLayout->setContentsMargins(14, 14, 14, 14);
    updateLayout->setSpacing(12);
    auto *modeRow = new QHBoxLayout;
    auto *indexMode = new QComboBox(updateTab);
    indexMode->setAccessibleName(QStringLiteral("更新方式"));
    indexMode->addItem(QStringLiteral("仅手动（推荐，打开时不扫描）"), 0);
    indexMode->addItem(QStringLiteral("文件变化后增量更新"), 1);
    indexMode->addItem(QStringLiteral("定时增量更新"), 2);
    indexMode->setCurrentIndex(indexMode->findData(m_indexMode));
    auto *interval = new QSpinBox(updateTab);
    interval->setAccessibleName(QStringLiteral("定时更新间隔"));
    interval->setRange(5, 1440);
    interval->setValue(m_indexIntervalMinutes);
    interval->setSuffix(QStringLiteral(" 分钟"));
    interval->setEnabled(m_indexMode == 2);
    modeRow->addWidget(new QLabel(QStringLiteral("更新方式："), updateTab));
    modeRow->addWidget(indexMode, 1);
    modeRow->addWidget(interval);
    updateLayout->addLayout(modeRow);
    connect(indexMode, QOverload<int>::of(&QComboBox::currentIndexChanged), interval,
            [indexMode, interval](int) {
                interval->setEnabled(indexMode->currentData().toInt() == 2);
            });

    auto *autoStart = new QCheckBox(QStringLiteral("登录后启动 AI 空间"), updateTab);
    autoStart->setChecked(m_autoStart);
    updateLayout->addWidget(autoStart);
    auto *syncKylin =
        new QCheckBox(QStringLiteral("同步目录到麒麟文件索引服务（如果已安装）"), updateTab);
    syncKylin->setChecked(true);
    updateLayout->addWidget(syncKylin);
    auto *indexNow = new QCheckBox(QStringLiteral("保存设置后立即更新一次索引"), updateTab);
    indexNow->setChecked(false);
    updateLayout->addWidget(indexNow);
    QString snapshotText = QStringLiteral("当前没有索引快照。");
    // The background loader owns the inventory. Settings never reparses it.
    if (QFileInfo::exists(indexPath())) {
        snapshotText = QStringLiteral("当前已加载：%1 项 · 快照修改于 %2")
                           .arg(m_entries.size())
                           .arg(QFileInfo(indexPath())
                                    .lastModified()
                                    .toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
    }
    auto *snapshotLabel = new QLabel(snapshotText, updateTab);
    snapshotLabel->setWordWrap(true);
    updateLayout->addWidget(snapshotLabel);
    auto *saveHint =
        new QLabel(QStringLiteral("索引器每次生成新快照后再原子替换旧文件；"
                                  "AI空间规则和设置单独持久化。关闭组件不会丢失已有索引。"),
                   updateTab);
    saveHint->setWordWrap(true);
    saveHint->setProperty("settingsHint", true);
    updateLayout->addWidget(saveHint);
    auto *idleHint = new QLabel(
        QStringLiteral("“快全量”和“增量”都不启动 OCR。"
                       "“OCR”只补全已标记的扫描 PDF/图片，低优先级逐文件处理并支持暂停续扫。"),
        updateTab);
    idleHint->setWordWrap(true);
    idleHint->setProperty("settingsHint", true);
    updateLayout->addWidget(idleHint);
    updateLayout->addStretch(1);
    tabs->addTab(updateTab, QStringLiteral("更新策略"));

    auto *appearanceTab = new QWidget(tabs);
    auto *appearanceLayout = new QVBoxLayout(appearanceTab);
    appearanceLayout->setContentsMargins(18, 18, 18, 18);
    appearanceLayout->setSpacing(12);
    auto *appearanceTitle = new QLabel(QStringLiteral("界面主题"), appearanceTab);
    appearanceTitle->setProperty("settingsSectionTitle", true);
    appearanceLayout->addWidget(appearanceTitle);
    auto *appearanceHint = new QLabel(
        QStringLiteral("选择 AI 空间的明暗主题。此设置不影响桌面和其他应用。"), appearanceTab);
    appearanceHint->setProperty("settingsSubtitle", true);
    appearanceHint->setWordWrap(true);
    appearanceLayout->addWidget(appearanceHint);
    // Hidden combo keeps the save logic simple; the cards drive it.
    auto *themeMode = new QComboBox(appearanceTab);
    themeMode->addItem(QStringLiteral("浅色雅致"), 2);
    themeMode->addItem(QStringLiteral("深邃暗夜"), 1);
    themeMode->setCurrentIndex(qMax(0, themeMode->findData(m_themeMode == 2 ? 2 : 1)));
    themeMode->hide();
    auto *themeCards = new QHBoxLayout;
    themeCards->setSpacing(14);
    auto *themeGroup = new QButtonGroup(appearanceTab);
    themeGroup->setExclusive(true);
    auto makeThemeCard = [&](int mode, const QString &title, const QColor &canvas,
                             const QColor &card, const QColor &accent, const QColor &ink) {
        const QSize previewSize(168, 96);
        const qreal dpr = devicePixelRatioF();
        QPixmap preview(previewSize * dpr);
        preview.setDevicePixelRatio(dpr);
        preview.fill(Qt::transparent);
        {
            QPainter p(&preview);
            p.setRenderHint(QPainter::Antialiasing);
            QPainterPath frame;
            frame.addRoundedRect(QRectF(0.5, 0.5, 167, 95), 9, 9);
            p.fillPath(frame, canvas);
            p.save();
            p.setClipPath(frame);
            p.fillRect(QRectF(0, 0, 168, 18), card);
            p.restore();
            p.setPen(Qt::NoPen);
            p.setBrush(accent);
            p.drawRoundedRect(QRectF(8, 5, 8, 8), 2.5, 2.5);
            QColor muted = ink;
            muted.setAlpha(90);
            p.setBrush(muted);
            p.drawRoundedRect(QRectF(20, 7, 34, 4), 2, 2);
            p.setBrush(card);
            p.drawRoundedRect(QRectF(8, 26, 48, 62), 6, 6);
            p.drawRoundedRect(QRectF(62, 26, 98, 62), 6, 6);
            p.setBrush(accent);
            p.drawRoundedRect(QRectF(70, 34, 56, 6), 3, 3);
            p.setBrush(muted);
            for (int i = 0; i < 3; ++i) {
                p.drawRoundedRect(QRectF(70, 48 + i * 12, 80 - i * 14, 5), 2.5, 2.5);
                p.drawRoundedRect(QRectF(14, 34 + i * 12, 34, 5), 2.5, 2.5);
            }
            p.setPen(QPen(QColor(0, 0, 0, 30), 1));
            p.setBrush(Qt::NoBrush);
            p.drawPath(frame);
        }
        auto *button = new QToolButton(appearanceTab);
        button->setProperty("themeCard", true);
        button->setCheckable(true);
        button->setChecked((m_themeMode == 2 ? 2 : 1) == mode);
        button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        button->setIcon(QIcon(preview));
        button->setIconSize(previewSize);
        button->setText(title);
        button->setCursor(Qt::PointingHandCursor);
        button->setMinimumSize(200, 150);
        themeGroup->addButton(button, mode);
        themeCards->addWidget(button);
        connect(button, &QToolButton::clicked, themeMode,
                [themeMode, mode] { themeMode->setCurrentIndex(themeMode->findData(mode)); });
    };
    makeThemeCard(2, QStringLiteral("浅色雅致"), QColor(QStringLiteral("#f4f6fa")),
                  QColor(QStringLiteral("#ffffff")), QColor(QStringLiteral("#2563eb")),
                  QColor(QStringLiteral("#0f172a")));
    makeThemeCard(1, QStringLiteral("深邃暗夜"), QColor(QStringLiteral("#0b1120")),
                  QColor(QStringLiteral("#131c31")), QColor(QStringLiteral("#3b82f6")),
                  QColor(QStringLiteral("#f1f5f9")));
    themeCards->addStretch(1);
    appearanceLayout->addLayout(themeCards);
    auto *appearanceDetail = new QLabel(
        QStringLiteral(
            "点击“保存设置”后，AI 空间将沿用所选主题。桌面设置窗口的配色不受影响。"),
        appearanceTab);
    appearanceDetail->setProperty("settingsHint", true);
    appearanceDetail->setWordWrap(true);
    appearanceLayout->addWidget(appearanceDetail);
    appearanceLayout->addStretch(1);
    tabs->addTab(appearanceTab, QStringLiteral("外观"));
    auto *knowledgeTab = new QWidget(tabs);
    auto *knowledgeLayout = new QVBoxLayout(knowledgeTab);
    knowledgeLayout->setContentsMargins(14, 14, 14, 14);
    knowledgeLayout->setSpacing(10);
    auto *knowledgePathRow = new QHBoxLayout;
    auto *knowledgePathEdit =
        new QLineEdit(QFileInfo(knowledgeDbPath()).absolutePath(), knowledgeTab);
    knowledgePathEdit->setAccessibleName(QStringLiteral("知识库位置"));
    auto *browseKnowledge = new QPushButton(QStringLiteral("管理知识库与建库…"), knowledgeTab);
    knowledgePathRow->addWidget(new QLabel(QStringLiteral("保存位置："), knowledgeTab));
    knowledgePathRow->addWidget(knowledgePathEdit, 1);
    knowledgePathRow->addWidget(browseKnowledge);
    knowledgeLayout->addLayout(knowledgePathRow);
    knowledgePathEdit->setReadOnly(true);
    browseKnowledge->setToolTip(
        QStringLiteral("设置存储位置、导入导出，或分阶段扫描、提取正文和补全 OCR。"));
    connect(browseKnowledge, &QPushButton::clicked, &dialog, [this, knowledgePathEdit] {
        showKnowledgeManager();
        knowledgePathEdit->setText(QFileInfo(knowledgeDbPath()).absolutePath());
    });
    auto *chunkRow = new QHBoxLayout;
    auto *knowledgeChunkSize = new QSpinBox(knowledgeTab);
    knowledgeChunkSize->setAccessibleName(QStringLiteral("片段长度"));
    knowledgeChunkSize->setRange(600, 3000);
    knowledgeChunkSize->setSingleStep(100);
    knowledgeChunkSize->setValue(m_knowledgeChunkSize);
    knowledgeChunkSize->setSuffix(QStringLiteral(" 字"));
    auto *knowledgeOverlap = new QSpinBox(knowledgeTab);
    knowledgeOverlap->setAccessibleName(QStringLiteral("上下文重叠"));
    knowledgeOverlap->setRange(0, qMin(600, knowledgeChunkSize->value() / 3));
    knowledgeOverlap->setSingleStep(20);
    knowledgeOverlap->setValue(m_knowledgeOverlap);
    knowledgeOverlap->setSuffix(QStringLiteral(" 字"));
    chunkRow->addWidget(new QLabel(QStringLiteral("片段长度："), knowledgeTab));
    chunkRow->addWidget(knowledgeChunkSize);
    chunkRow->addSpacing(18);
    chunkRow->addWidget(new QLabel(QStringLiteral("上下文重叠："), knowledgeTab));
    chunkRow->addWidget(knowledgeOverlap);
    chunkRow->addStretch(1);
    knowledgeLayout->addLayout(chunkRow);
    auto *rechunkHint = new QLabel(QStringLiteral("修改片段长度或上下文重叠后，下次建库会重新处理全"
                                                  "部文档；PDF 可能重新渲染，OCR 页缓存可复用。"),
                                   knowledgeTab);
    rechunkHint->setWordWrap(true);
    rechunkHint->setProperty("settingsHint", true);
    knowledgeLayout->addWidget(rechunkHint);
    connect(knowledgeChunkSize, QOverload<int>::of(&QSpinBox::valueChanged), knowledgeOverlap,
            [knowledgeOverlap](int value) { knowledgeOverlap->setMaximum(qMin(600, value / 3)); });
    auto *buildKnowledgeNow = new QCheckBox(QStringLiteral("保存后打开建库向导"), knowledgeTab);
    knowledgeLayout->addWidget(buildKnowledgeNow);
    // Two queued tasks would compete for the same library immediately after save.
    connect(buildKnowledgeNow, &QCheckBox::toggled, indexNow, [indexNow](bool on) {
        if (on)
            indexNow->setChecked(false);
    });
    connect(indexNow, &QCheckBox::toggled, buildKnowledgeNow, [buildKnowledgeNow](bool on) {
        if (on)
            buildKnowledgeNow->setChecked(false);
    });
    const QString exclusiveHint =
        QStringLiteral("保存后只能执行一项操作：更新索引或打开建库向导。选择此项将取消另一项。");
    buildKnowledgeNow->setToolTip(exclusiveHint);
    indexNow->setToolTip(exclusiveHint);
    QString knowledgeStatus = QStringLiteral("尚未建立知识库");
    const QString existingKnowledgeDb = knowledgeDbPath();
    if (QFileInfo::exists(existingKnowledgeDb)) {
        knowledgeStatus =
            QStringLiteral("现有知识库：%1 MB · %2")
                .arg(QFileInfo(existingKnowledgeDb).size() / 1024.0 / 1024.0, 0, 'f', 1)
                .arg(existingKnowledgeDb);
    }
    const QString configuredKnowledgeDb =
        QDir(m_knowledgeDirectory).filePath(QStringLiteral("smart-space-knowledge.sqlite"));
    if (QFileInfo(existingKnowledgeDb).absoluteFilePath() !=
        QFileInfo(configuredKnowledgeDb).absoluteFilePath())
        knowledgeStatus += QStringLiteral("\n当前仍使用旧位置的知识库；选择新存储盘不会自动复制或删"
                                          "除旧库，可在向导显式建库或导出。 ");
    auto *knowledgeHint = new QLabel(
        knowledgeStatus + QStringLiteral("\n可在向导中管理存储位置、导入导出或分阶段建库。"
                                         "打开向导不会自动开始建库。"),
        knowledgeTab);
    knowledgeHint->setWordWrap(true);
    knowledgeHint->setProperty("settingsHint", true);
    knowledgeLayout->addWidget(knowledgeHint);
    knowledgeLayout->addStretch(1);
    tabs->addTab(knowledgeTab, QStringLiteral("知识库"));

    auto *cloudOcrScroll = new QScrollArea(tabs);
    cloudOcrScroll->setObjectName(QStringLiteral("settingsPageScroll"));
    cloudOcrScroll->setWidgetResizable(true);
    cloudOcrScroll->setFrameShape(QFrame::NoFrame);
    cloudOcrScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *cloudOcrTab = new QWidget(cloudOcrScroll);
    cloudOcrTab->setObjectName(QStringLiteral("settingsPage"));
    auto *cloudOcrLayout = new QVBoxLayout(cloudOcrTab);
    cloudOcrLayout->setContentsMargins(14, 14, 14, 14);
    cloudOcrLayout->setSpacing(10);
    const QJsonObject cloudCfg = loadCloudOcrConfig();

    auto *cloudOcrHeading =
        new QLabel(QStringLiteral("阿里百炼视觉 OCR 加速（仅 OCR）"), cloudOcrTab);
    cloudOcrHeading->setProperty("settingsSectionTitle", true);
    cloudOcrLayout->addWidget(cloudOcrHeading);
    auto *cloudOcrDesc =
        new QLabel(QStringLiteral("点击主界面「③ OCR补全」时优先调用阿里云视觉模型提取文字与表格，"
                                  "结果自动写入本地 ocr-cache 永久复用；不做摘要或关键词改写。"),
                   cloudOcrTab);
    cloudOcrDesc->setProperty("settingsSubtitle", true);
    cloudOcrDesc->setWordWrap(true);
    cloudOcrLayout->addWidget(cloudOcrDesc);

    auto *cloudOcrEnabled = new QCheckBox(
        QStringLiteral("启用阿里视觉 OCR 加速（仅识别待办图片 / 扫描 PDF）"), cloudOcrTab);
    cloudOcrEnabled->setObjectName(QStringLiteral("cloudOcrEnabled"));
    cloudOcrEnabled->setChecked(cloudCfg.value(QStringLiteral("enabled")).toBool());

    auto *importRow = new QHBoxLayout;
    importRow->addWidget(cloudOcrEnabled, 1);
    auto *cloudOcrImportStation =
        new QPushButton(QStringLiteral("导入 AI 小站模型配置…"), cloudOcrTab);
    cloudOcrImportStation->setObjectName(QStringLiteral("cloudOcrImportStation"));
    cloudOcrImportStation->setToolTip(QStringLiteral(
        "从本机 AI小站（DeepSeek Harness / Claude）与 CC Switch 导入接口、密钥及模型"));
    importRow->addWidget(cloudOcrImportStation);
    cloudOcrLayout->addLayout(importRow);

    auto *cloudOcrImportHint = new QLabel(cloudOcrTab);
    cloudOcrImportHint->setObjectName(QStringLiteral("cloudOcrImportHint"));
    cloudOcrImportHint->setWordWrap(true);
    cloudOcrImportHint->setProperty("settingsHint", true);
    cloudOcrImportHint->hide();
    cloudOcrLayout->addWidget(cloudOcrImportHint);

    auto *cloudOcrFormHost = new QWidget(cloudOcrTab);
    auto *cloudOcrForm = new QFormLayout(cloudOcrFormHost);
    cloudOcrForm->setContentsMargins(0, 4, 0, 4);
    cloudOcrForm->setSpacing(8);

    auto makeRowWidget = [cloudOcrTab](QWidget *primary, QWidget *secondary = nullptr,
                                       QWidget *tertiary = nullptr) {
        auto *box = new QWidget(cloudOcrTab);
        auto *row = new QHBoxLayout(box);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(8);
        row->addWidget(primary, 1);
        if (secondary)
            row->addWidget(secondary);
        if (tertiary)
            row->addWidget(tertiary);
        return box;
    };

    auto *cloudOcrApiKey =
        new QLineEdit(cloudCfg.value(QStringLiteral("api_key")).toString(), cloudOcrTab);
    cloudOcrApiKey->setObjectName(QStringLiteral("cloudOcrApiKey"));
    cloudOcrApiKey->setAccessibleName(QStringLiteral("API Key（导入配置后无需手填）"));
    cloudOcrApiKey->setEchoMode(QLineEdit::Password);
    auto updateApiKeyPlaceholder = [cloudOcrApiKey] {
        const QString key = cloudOcrApiKey->text().trimmed();
        if (key.isEmpty()) {
            cloudOcrApiKey->setPlaceholderText(
                QStringLiteral("可点上方「导入 AI 小站模型配置…」自动填入，或手动粘贴 API Key"));
        } else {
            cloudOcrApiKey->setPlaceholderText(QStringLiteral("已配置密钥。输入新密钥可替换。"));
        }
    };
    updateApiKeyPlaceholder();
    connect(cloudOcrApiKey, &QLineEdit::textChanged, cloudOcrTab, updateApiKeyPlaceholder);
    auto *toggleApiKey = new QPushButton(QStringLiteral("显示 API Key"), cloudOcrTab);
    // The external form must never switch the hidden editor to Normal:
    // the settings bridge exports normal line edits as ordinary page data.
    if (LquiSettings::buildingForm())
        toggleApiKey->hide();
    connect(toggleApiKey, &QPushButton::clicked, cloudOcrTab, [cloudOcrApiKey, toggleApiKey] {
        const bool hidden = cloudOcrApiKey->echoMode() == QLineEdit::Password;
        cloudOcrApiKey->setEchoMode(hidden ? QLineEdit::Normal : QLineEdit::Password);
        toggleApiKey->setText(hidden ? QStringLiteral("隐藏 API Key")
                                     : QStringLiteral("显示 API Key"));
    });
    cloudOcrForm->addRow(QStringLiteral("API Key："), makeRowWidget(cloudOcrApiKey, toggleApiKey));

    auto *cloudOcrBaseUrl =
        new QLineEdit(cloudCfg.value(QStringLiteral("base_url")).toString(), cloudOcrTab);
    cloudOcrBaseUrl->setObjectName(QStringLiteral("cloudOcrBaseUrl"));
    cloudOcrBaseUrl->setAccessibleName(QStringLiteral("接口地址"));
    cloudOcrBaseUrl->setPlaceholderText(
        QStringLiteral("https://token-plan.cn-beijing.maas.aliyuncs.com/compatible-mode/v1"));
    cloudOcrForm->addRow(QStringLiteral("接口地址："), cloudOcrBaseUrl);

    auto *cloudOcrModel = new QComboBox(cloudOcrTab);
    cloudOcrModel->setObjectName(QStringLiteral("cloudOcrModel"));
    cloudOcrModel->setAccessibleName(QStringLiteral("OCR 模型"));
    cloudOcrModel->setEditable(true);
    cloudOcrModel->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    cloudOcrModel->setMinimumContentsLength(22);
    cloudOcrModel->addItems(
        {QStringLiteral("deepseek-v4.1-flash"), QStringLiteral("deepseek-v4.1-flash-1214"),
         QStringLiteral("deepseek-v4.1-flash-1017"), QStringLiteral("qwen3.8-flash"),
         QStringLiteral("qwen3.6-flash"), QStringLiteral("qwen3.6-plus"),
         QStringLiteral("qwen3.7-plus"), QStringLiteral("kimi-k2.6"), QStringLiteral("kimi-k2.5"),
         QStringLiteral("qwen-vl-ocr"), QStringLiteral("qwen-vl-ocr-latest"),
         QStringLiteral("qwen-vl-plus")});
    cloudOcrModel->setCurrentText(
        cloudCfg.value(QStringLiteral("model")).toString(QStringLiteral("qwen-vl-ocr")));
    auto *cloudOcrFetchModels = new QPushButton(QStringLiteral("获取模型"), cloudOcrTab);
    cloudOcrFetchModels->setObjectName(QStringLiteral("cloudOcrFetchModels"));
    cloudOcrFetchModels->setToolTip(QStringLiteral("从当前接口拉取全部可用模型供手动选择"));
    cloudOcrForm->addRow(QStringLiteral("OCR 模型："),
                         makeRowWidget(cloudOcrModel, cloudOcrFetchModels));

    auto *cloudOcrMode = new QComboBox(cloudOcrTab);
    cloudOcrMode->setObjectName(QStringLiteral("cloudOcrMode"));
    cloudOcrMode->setAccessibleName(QStringLiteral("识别范围"));
    cloudOcrMode->addItem(QStringLiteral("仅扫描 PDF（最省 Token，推荐）"),
                          QStringLiteral("pending-pdfs"));
    cloudOcrMode->addItem(QStringLiteral("扫描 PDF + 待识别图片"), QStringLiteral("all-pending"));
    cloudOcrMode->addItem(QStringLiteral("仅待识别图片"), QStringLiteral("pending-images"));
    cloudOcrMode->addItem(QStringLiteral("仅失败项"), QStringLiteral("failed"));
    const int modeIdx = cloudOcrMode->findData(
        cloudCfg.value(QStringLiteral("mode")).toString(QStringLiteral("pending-pdfs")));
    cloudOcrMode->setCurrentIndex(qMax(0, modeIdx));
    cloudOcrForm->addRow(QStringLiteral("识别范围："), cloudOcrMode);

    auto *cloudOcrScope =
        new QLineEdit(cloudCfg.value(QStringLiteral("scope")).toString(), cloudOcrTab);
    cloudOcrScope->setObjectName(QStringLiteral("cloudOcrScope"));
    cloudOcrScope->setAccessibleName(QStringLiteral("目录白名单"));
    cloudOcrScope->setPlaceholderText(
        QStringLiteral("可选：仅处理指定目录（留空则覆盖全部索引目录）"));
    auto *browseScope = new QPushButton(QStringLiteral("选择目录…"), cloudOcrTab);
    auto *clearScope = new QPushButton(QStringLiteral("清空目录"), cloudOcrTab);
    connect(browseScope, &QPushButton::clicked, &dialog, [&dialog, cloudOcrScope] {
        const QString dir = AiSpaceUi::chooseDirectory(dialog.window(),
                                                       QStringLiteral("选择云端 OCR 优先加速目录"));
        if (!dir.isEmpty())
            cloudOcrScope->setText(dir);
    });
    connect(clearScope, &QPushButton::clicked, cloudOcrScope, &QLineEdit::clear);
    cloudOcrForm->addRow(QStringLiteral("目录白名单："),
                         makeRowWidget(cloudOcrScope, browseScope, clearScope));

    auto *cloudOcrMaxPages = new QSpinBox(cloudOcrTab);
    cloudOcrMaxPages->setObjectName(QStringLiteral("cloudOcrMaxPages"));
    cloudOcrMaxPages->setAccessibleName(QStringLiteral("单次最大页数"));
    cloudOcrMaxPages->setRange(1, 5000);
    cloudOcrMaxPages->setValue(
        qBound(1, cloudCfg.value(QStringLiteral("max_pages")).toInt(50), 5000));
    cloudOcrMaxPages->setSuffix(QStringLiteral(" 页/次"));
    auto *cloudOcrMaxTokens = new QSpinBox(cloudOcrTab);
    cloudOcrMaxTokens->setObjectName(QStringLiteral("cloudOcrMaxTokens"));
    cloudOcrMaxTokens->setAccessibleName(QStringLiteral("单次 Token 上限"));
    cloudOcrMaxTokens->setRange(5000, 5000000);
    cloudOcrMaxTokens->setSingleStep(10000);
    cloudOcrMaxTokens->setValue(
        qBound(5000, cloudCfg.value(QStringLiteral("max_tokens")).toInt(200000), 5000000));
    cloudOcrMaxTokens->setSuffix(QStringLiteral(" tokens/次"));
    auto *cloudOcrMinKiB = new QSpinBox(cloudOcrTab);
    cloudOcrMinKiB->setObjectName(QStringLiteral("cloudOcrMinKiB"));
    cloudOcrMinKiB->setAccessibleName(QStringLiteral("跳过小图阈值"));
    cloudOcrMinKiB->setRange(0, 2048);
    cloudOcrMinKiB->setValue(
        qBound(0, cloudCfg.value(QStringLiteral("min_bytes")).toInt(30720) / 1024, 2048));
    cloudOcrMinKiB->setSuffix(QStringLiteral(" KB 以下跳过"));
    auto *cloudOcrWorkers = new QSpinBox(cloudOcrTab);
    cloudOcrWorkers->setObjectName(QStringLiteral("cloudOcrWorkers"));
    cloudOcrWorkers->setAccessibleName(QStringLiteral("并发路数"));
    cloudOcrWorkers->setRange(1, 8);
    cloudOcrWorkers->setValue(qBound(1, cloudCfg.value(QStringLiteral("workers")).toInt(4), 8));
    cloudOcrWorkers->setSuffix(QStringLiteral(" 路并发"));
    cloudOcrForm->addRow(QStringLiteral("单次最大页数："), cloudOcrMaxPages);
    cloudOcrForm->addRow(QStringLiteral("单次 Token 上限："), cloudOcrMaxTokens);
    cloudOcrForm->addRow(QStringLiteral("跳过小图阈值："), cloudOcrMinKiB);
    cloudOcrForm->addRow(QStringLiteral("并发请求路数："), cloudOcrWorkers);
    cloudOcrLayout->addWidget(cloudOcrFormHost);

    auto *cloudOcrCostGuide = new QLabel(
        QStringLiteral(
            "Token 消耗参考（实测关闭深度思考 · 最长边 1600px · 以 deepseek-v4.1-flash 为例）：\n"
            "• 10 页扫描 PDF：约 1.4 万～1.6 万 tokens（页均约 1,450 tokens，Token Plan 约折合 "
            "3.5～4 Credits，推荐开启）\n"
            "• 1,000 张图片（已跳过 30 KB 以下小图）：约 60 万～130 万 tokens（均约 90 万 "
            "tokens，约折合 220～300 Credits；qwen3-flash 约 100 万～180 万 "
            "tokens），建议按需选择或配合「目录白名单」使用\n"
            "• 同内容重复文件（如微信多份相同附件）自动按文件内容哈希去重复用，0 Token 免重复调用"),
        cloudOcrTab);
    cloudOcrCostGuide->setObjectName(QStringLiteral("cloudOcrCostGuide"));
    cloudOcrCostGuide->setWordWrap(true);
    cloudOcrCostGuide->setTextInteractionFlags(Qt::TextSelectableByMouse);
    cloudOcrCostGuide->setProperty("settingsHint", true);
    cloudOcrLayout->addWidget(cloudOcrCostGuide);

    auto *cloudOcrCacheOnly = new QCheckBox(
        QStringLiteral(
            "云端跑完本轮预算后，仅入库云端与已有缓存结果（跳过剩余项的本地 Tesseract）"),
        cloudOcrTab);
    cloudOcrCacheOnly->setObjectName(QStringLiteral("cloudOcrCacheOnly"));
    cloudOcrCacheOnly->setChecked(cloudCfg.value(QStringLiteral("cache_only_local")).toBool(true));
    cloudOcrLayout->addWidget(cloudOcrCacheOnly);

    auto *cloudOcrDisableThinking = new QCheckBox(
        QStringLiteral(
            "OCR 时关闭深度思考（对 deepseek-v4.1-flash / qwen3-flash 省 Token 且更快，推荐）"),
        cloudOcrTab);
    cloudOcrDisableThinking->setObjectName(QStringLiteral("cloudOcrDisableThinking"));
    cloudOcrDisableThinking->setChecked(
        cloudCfg.value(QStringLiteral("disable_thinking")).toBool(true));
    cloudOcrLayout->addWidget(cloudOcrDisableThinking);

    auto *statsHeading = new QLabel(QStringLiteral("预检与 Token 消耗统计"), cloudOcrTab);
    statsHeading->setProperty("settingsSectionTitle", true);
    cloudOcrLayout->addWidget(statsHeading);
    auto *cloudOcrActionRow = new QHBoxLayout;
    auto *cloudOcrDryRun =
        new QPushButton(QStringLiteral("预检待识别页数（0 Token）"), cloudOcrTab);
    auto *cloudOcrTestVision =
        new QPushButton(QStringLiteral("测试所选模型（1 小图）"), cloudOcrTab);
    cloudOcrTestVision->setObjectName(QStringLiteral("cloudOcrTestVision"));
    auto *cloudOcrRefreshStats = new QPushButton(QStringLiteral("刷新统计"), cloudOcrTab);
    cloudOcrActionRow->addWidget(cloudOcrDryRun);
    cloudOcrActionRow->addWidget(cloudOcrTestVision);
    cloudOcrActionRow->addWidget(cloudOcrRefreshStats);
    cloudOcrActionRow->addStretch(1);
    cloudOcrLayout->addLayout(cloudOcrActionRow);

    auto *cloudOcrDryRunResult = new QLabel(cloudOcrTab);
    cloudOcrDryRunResult->setObjectName(QStringLiteral("cloudOcrDryRunResult"));
    cloudOcrDryRunResult->setWordWrap(true);
    cloudOcrDryRunResult->setProperty("settingsHint", true);
    cloudOcrDryRunResult->hide();
    cloudOcrLayout->addWidget(cloudOcrDryRunResult);

    auto *cloudOcrStatsLabel = new QLabel(cloudOcrUsageSummaryText(), cloudOcrTab);
    cloudOcrStatsLabel->setObjectName(QStringLiteral("cloudOcrStatsLabel"));
    cloudOcrStatsLabel->setWordWrap(true);
    cloudOcrStatsLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    cloudOcrStatsLabel->setProperty("settingsHint", true);
    cloudOcrLayout->addWidget(cloudOcrStatsLabel);

    connect(
        cloudOcrRefreshStats, &QPushButton::clicked, cloudOcrStatsLabel,
        [this, cloudOcrStatsLabel] { cloudOcrStatsLabel->setText(cloudOcrUsageSummaryText()); });
    auto runCloudHelper = [this, cloudOcrTab](
                              const QStringList &flags, const QJsonObject &stdinObj,
                              const std::function<void(int, const QByteArray &, const QByteArray &)>
                                  &done) {
        const QString script =
            QFileInfo(knowledgeWorkerPath()).dir().filePath(QStringLiteral("cloud_ocr_alibaba.py"));
        if (!QFileInfo::exists(script)) {
            done(-1, {}, QStringLiteral("未找到云端 OCR 脚本：%1").arg(script).toUtf8());
            return;
        }
        auto *proc = new QProcess(cloudOcrTab);
        auto out = std::make_shared<QByteArray>();
        connect(proc, &QProcess::readyReadStandardOutput, proc,
                [proc, out] { out->append(proc->readAllStandardOutput()); });
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), cloudOcrTab,
                [proc, out, done](int code, QProcess::ExitStatus) {
                    const QByteArray err = proc->readAllStandardError();
                    proc->deleteLater();
                    done(code, *out, err);
                });
        QStringList args{script};
        args << flags;
        proc->start(QStandardPaths::findExecutable(QStringLiteral("python3")), args);
        if (!stdinObj.isEmpty()) {
            proc->write(QJsonDocument(stdinObj).toJson(QJsonDocument::Compact));
        }
        proc->closeWriteChannel();
    };
    auto triggerFetchModels = [runCloudHelper, cloudOcrTab, cloudOcrFetchModels, cloudOcrBaseUrl,
                               cloudOcrApiKey, cloudOcrModel,
                               cloudOcrImportHint](const QString &preferModel) {
        const QString apiKey = cloudOcrApiKey->text().trimmed();
        const QString baseUrl = cloudOcrBaseUrl->text().trimmed();
        if (apiKey.isEmpty() || baseUrl.isEmpty()) {
            cloudOcrImportHint->setText(
                QStringLiteral("请先填写接口地址和 API Key，再获取模型列表。"));
            cloudOcrImportHint->show();
            return;
        }
        cloudOcrFetchModels->setEnabled(false);
        cloudOcrImportHint->setText(QStringLiteral("正在从接口拉取可用模型列表…"));
        cloudOcrImportHint->show();
        const QJsonObject payload{{QStringLiteral("base_url"), baseUrl},
                                  {QStringLiteral("api_key"), apiKey}};
        runCloudHelper({QStringLiteral("--list-models"), QStringLiteral("--stdin-config")}, payload,
                       [cloudOcrFetchModels, cloudOcrModel, cloudOcrImportHint,
                        preferModel](int code, const QByteArray &out, const QByteArray &err) {
                           cloudOcrFetchModels->setEnabled(true);
                           const QJsonObject obj = QJsonDocument::fromJson(out.trimmed()).object();
                           if (code != 0 || !obj.value(QStringLiteral("ok")).toBool()) {
                               const QString msg =
                                   obj.value(QStringLiteral("error")).toString().isEmpty()
                                       ? QString::fromUtf8(err).trimmed()
                                       : obj.value(QStringLiteral("error")).toString();
                               cloudOcrImportHint->setText(
                                   QStringLiteral("拉取模型列表失败：%1").arg(msg.left(200)));
                               return;
                           }
                           const QJsonArray models = obj.value(QStringLiteral("models")).toArray();
                           const QString current = preferModel.isEmpty()
                                                       ? cloudOcrModel->currentText().trimmed()
                                                       : preferModel;
                           QStringList items;
                           for (const QJsonValue &v : models) {
                               const QString m = v.toString().trimmed();
                               if (!m.isEmpty() && !items.contains(m))
                                   items << m;
                           }
                           if (!current.isEmpty() && !items.contains(current))
                               items.prepend(current);
                           {
                               const QSignalBlocker blocker(cloudOcrModel);
                               cloudOcrModel->clear();
                               cloudOcrModel->addItems(items);
                               if (!current.isEmpty())
                                   cloudOcrModel->setCurrentText(current);
                           }
                           cloudOcrImportHint->setText(
                               QStringLiteral("已获取 %1 个可用模型（密钥与接口已填入，无需手填 "
                                              "API Key），请在「OCR 模型」中选择后点「保存设置」。")
                                   .arg(models.size()));
                       });
    };
    connect(cloudOcrFetchModels, &QPushButton::clicked, cloudOcrTab,
            [triggerFetchModels] { triggerFetchModels(QString()); });
    connect(
        cloudOcrImportStation, &QPushButton::clicked, cloudOcrTab,
        [this, runCloudHelper, triggerFetchModels, cloudOcrTab, cloudOcrImportStation,
         cloudOcrImportHint, cloudOcrApiKey, cloudOcrBaseUrl, cloudOcrModel, cloudOcrEnabled] {
            cloudOcrImportStation->setEnabled(false);
            cloudOcrImportHint->setText(QStringLiteral("正在扫描 AI小站 / CC Switch 配置…"));
            cloudOcrImportHint->show();
            runCloudHelper(
                {QStringLiteral("--discover-profiles")}, QJsonObject(),
                [this, triggerFetchModels, cloudOcrTab, cloudOcrImportStation, cloudOcrImportHint,
                 cloudOcrApiKey, cloudOcrBaseUrl, cloudOcrModel,
                 cloudOcrEnabled](int code, const QByteArray &out, const QByteArray &err) {
                    cloudOcrImportStation->setEnabled(true);
                    const QJsonObject obj = QJsonDocument::fromJson(out.trimmed()).object();
                    const QJsonArray profiles = obj.value(QStringLiteral("profiles")).toArray();
                    if (code != 0 || profiles.isEmpty()) {
                        cloudOcrImportHint->setText(
                            QStringLiteral("未检测到可导入的 AI小站 / CC Switch 配置%1")
                                .arg(err.isEmpty()
                                         ? QString()
                                         : QStringLiteral("（%1）").arg(
                                               QString::fromUtf8(err).trimmed().left(120))));
                        return;
                    }
                    QJsonObject chosen = profiles.first().toObject();
                    if (profiles.size() > 1) {
                        QDialog picker(cloudOcrTab->window());
                        picker.setWindowTitle(
                            QStringLiteral("选择要导入的 AI小站 / CC Switch 配置"));
                        picker.resize(620, 320);
                        auto *lay = new QVBoxLayout(&picker);
                        auto *tip = new QLabel(QStringLiteral("检测到多个本地模型配置，选择后将填入"
                                                              "接口与密钥，并拉取模型列表供手选："),
                                               &picker);
                        tip->setWordWrap(true);
                        lay->addWidget(tip);
                        auto *list = new QListWidget(&picker);
                        for (int i = 0; i < profiles.size(); ++i) {
                            const QJsonObject p = profiles.at(i).toObject();
                            const QString activeTag = p.value(QStringLiteral("active")).toBool()
                                                          ? QStringLiteral(" [当前使用]")
                                                          : QString();
                            const QString text =
                                QStringLiteral("%1%2\n接口：%3 | 默认模型：%4 | Key：%5")
                                    .arg(p.value(QStringLiteral("label")).toString(), activeTag,
                                         p.value(QStringLiteral("base_url")).toString(),
                                         p.value(QStringLiteral("default_model")).toString(),
                                         p.value(QStringLiteral("api_key_masked")).toString());
                            auto *item = new QListWidgetItem(text, list);
                            item->setData(Qt::UserRole, i);
                        }
                        list->setCurrentRow(0);
                        lay->addWidget(list, 1);
                        auto *btns = new QDialogButtonBox(
                            QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &picker);
                        btns->button(QDialogButtonBox::Ok)->setText(QStringLiteral("导入"));
                        btns->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
                        picker.setObjectName("stationProfilePicker");
                        AiSpaceUi::styleSheetDialog(&picker, m_themeMode == 2);
                        connect(btns, &QDialogButtonBox::accepted, &picker, &QDialog::accept);
                        connect(btns, &QDialogButtonBox::rejected, &picker, &QDialog::reject);
                        connect(list, &QListWidget::itemDoubleClicked, &picker,
                                [&picker](QListWidgetItem *) { picker.accept(); });
                        lay->addWidget(btns);
                        if (picker.exec() != QDialog::Accepted || !list->currentItem()) {
                            cloudOcrImportHint->setText(QStringLiteral("已取消导入。"));
                            return;
                        }
                        chosen =
                            profiles.at(list->currentItem()->data(Qt::UserRole).toInt()).toObject();
                    }
                    cloudOcrBaseUrl->setText(chosen.value(QStringLiteral("base_url")).toString());
                    cloudOcrApiKey->setText(chosen.value(QStringLiteral("api_key")).toString());
                    cloudOcrEnabled->setChecked(true);
                    QStringList modelItems;
                    for (const QJsonValue &mv : chosen.value(QStringLiteral("models")).toArray()) {
                        const QString m = mv.toString().trimmed();
                        if (!m.isEmpty() && !modelItems.contains(m))
                            modelItems << m;
                    }
                    for (int i = 0; i < cloudOcrModel->count(); ++i) {
                        const QString m = cloudOcrModel->itemText(i).trimmed();
                        if (!m.isEmpty() && !modelItems.contains(m))
                            modelItems << m;
                    }
                    const QString defModel =
                        chosen.value(QStringLiteral("default_model")).toString().trimmed();
                    if (!modelItems.isEmpty()) {
                        const QSignalBlocker blocker(cloudOcrModel);
                        cloudOcrModel->clear();
                        cloudOcrModel->addItems(modelItems);
                        if (!defModel.isEmpty())
                            cloudOcrModel->setCurrentText(defModel);
                    }
                    cloudOcrImportHint->setText(
                        QStringLiteral("已导入「%1」，正在拉取该接口全部可用模型…")
                            .arg(chosen.value(QStringLiteral("label")).toString()));
                    triggerFetchModels(defModel);
                });
        });
    connect(
        cloudOcrTestVision, &QPushButton::clicked, cloudOcrTab,
        [runCloudHelper, cloudOcrTestVision, cloudOcrDryRunResult, cloudOcrBaseUrl, cloudOcrApiKey,
         cloudOcrModel, cloudOcrDisableThinking] {
            const QString apiKey = cloudOcrApiKey->text().trimmed();
            const QString baseUrl = cloudOcrBaseUrl->text().trimmed();
            const QString model = cloudOcrModel->currentText().trimmed();
            if (apiKey.isEmpty() || baseUrl.isEmpty() || model.isEmpty()) {
                cloudOcrDryRunResult->setText(
                    QStringLiteral("请先填写接口地址、API Key 并选择要测试的 OCR 模型。"));
                cloudOcrDryRunResult->show();
                return;
            }
            cloudOcrTestVision->setEnabled(false);
            cloudOcrDryRunResult->setText(
                QStringLiteral("正在用「%1」发送 1 张小图测试视觉 OCR 能力…").arg(model));
            cloudOcrDryRunResult->show();
            const QJsonObject payload{
                {QStringLiteral("base_url"), baseUrl},
                {QStringLiteral("api_key"), apiKey},
                {QStringLiteral("model"), model},
                {QStringLiteral("disable_thinking"), cloudOcrDisableThinking->isChecked()}};
            runCloudHelper(
                {QStringLiteral("--test-vision"), QStringLiteral("--stdin-config")}, payload,
                [cloudOcrTestVision, cloudOcrDryRunResult](int code, const QByteArray &out,
                                                           const QByteArray &err) {
                    cloudOcrTestVision->setEnabled(true);
                    const QJsonObject obj = QJsonDocument::fromJson(out.trimmed()).object();
                    if (code != 0 || !obj.value(QStringLiteral("ok")).toBool()) {
                        const QString msg = obj.value(QStringLiteral("error")).toString().isEmpty()
                                                ? QString::fromUtf8(err).trimmed()
                                                : obj.value(QStringLiteral("error")).toString();
                        cloudOcrDryRunResult->setText(
                            QStringLiteral(
                                "模型「%1」视觉测试失败（可能为纯文本模型或该套餐无此模型）：%2")
                                .arg(obj.value(QStringLiteral("model")).toString(), msg.left(240)));
                        return;
                    }
                    const QLocale loc;
                    cloudOcrDryRunResult->setText(
                        QStringLiteral("视觉测试通过（%1）：识别结果「%2」 · 本次消耗 %3 "
                                       "tokens（输入 %4 / 输出 %5）")
                            .arg(obj.value(QStringLiteral("model")).toString(),
                                 obj.value(QStringLiteral("text")).toString().simplified().left(80),
                                 loc.toString(obj.value(QStringLiteral("total_tokens")).toInt()),
                                 loc.toString(obj.value(QStringLiteral("prompt_tokens")).toInt()),
                                 loc.toString(
                                     obj.value(QStringLiteral("completion_tokens")).toInt())));
                });
        });
    connect(
        cloudOcrDryRun, &QPushButton::clicked, cloudOcrTab,
        [this, cloudOcrTab, cloudOcrDryRun, cloudOcrDryRunResult, cloudOcrMode, cloudOcrScope,
         cloudOcrMinKiB, cloudOcrMaxPages] {
            const QString script = QFileInfo(knowledgeWorkerPath())
                                       .dir()
                                       .filePath(QStringLiteral("cloud_ocr_alibaba.py"));
            if (!QFileInfo::exists(script)) {
                cloudOcrDryRunResult->setText(
                    QStringLiteral("未找到云端 OCR 脚本：%1").arg(script));
                cloudOcrDryRunResult->show();
                return;
            }
            cloudOcrDryRun->setEnabled(false);
            cloudOcrDryRunResult->setText(QStringLiteral("正在预检待识别文档（0 Token）…"));
            cloudOcrDryRunResult->show();
            auto *proc = new QProcess(cloudOcrTab);
            auto output = std::make_shared<QByteArray>();
            connect(proc, &QProcess::readyReadStandardOutput, proc,
                    [proc, output] { output->append(proc->readAllStandardOutput()); });
            connect(
                proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), cloudOcrTab,
                [proc, output, cloudOcrDryRun, cloudOcrDryRunResult](int code,
                                                                     QProcess::ExitStatus) {
                    cloudOcrDryRun->setEnabled(true);
                    const QByteArray err = proc->readAllStandardError();
                    proc->deleteLater();
                    const QJsonObject obj = QJsonDocument::fromJson(output->trimmed()).object();
                    if (code != 0 || obj.isEmpty()) {
                        cloudOcrDryRunResult->setText(
                            QStringLiteral("预检失败：%1")
                                .arg(QString::fromUtf8(err).trimmed().left(200)));
                        return;
                    }
                    const QLocale loc;
                    cloudOcrDryRunResult->setText(
                        QStringLiteral(
                            "预检完成（0 Token）：匹配 %1 份文档 · 本轮待处理 %2 页 · "
                            "已命中缓存 %3 页 · 去重免调 %4 页 · 跳过小图 %5 张 · 预估约 %6 tokens")
                            .arg(loc.toString(obj.value("files_considered").toInt()),
                                 loc.toString(obj.value("pages_to_process").toInt()),
                                 loc.toString(obj.value("cache_hits").toInt()),
                                 loc.toString(obj.value("dedup_hits").toInt()),
                                 loc.toString(obj.value("skipped_small").toInt()),
                                 loc.toString(obj.value("estimated_tokens").toInt())));
                });
            const QString db = knowledgeDbPath();
            QStringList args{
                script,
                QStringLiteral("--db"),
                db,
                QStringLiteral("--cache-dir"),
                QDir(QFileInfo(db).absolutePath()).filePath(QStringLiteral("ocr-cache")),
                QStringLiteral("--usage-log"),
                cloudOcrUsageLogPath(),
                QStringLiteral("--mode"),
                cloudOcrMode->currentData().toString(),
                QStringLiteral("--scope"),
                cloudOcrScope->text().trimmed(),
                QStringLiteral("--min-bytes"),
                QString::number(cloudOcrMinKiB->value() * 1024),
                QStringLiteral("--max-pages"),
                QString::number(cloudOcrMaxPages->value()),
                QStringLiteral("--ocr-languages"),
                m_ocrLanguages,
                QStringLiteral("--dry-run")};
            proc->start(QStandardPaths::findExecutable(QStringLiteral("python3")), args);
        });

    cloudOcrLayout->addStretch(1);
    cloudOcrScroll->setWidget(cloudOcrTab);
    tabs->addTab(cloudOcrScroll, QStringLiteral("云端 OCR"));

    auto *skillTab = new QWidget(tabs);
    auto *skillLayout = new QVBoxLayout(skillTab);
    skillLayout->setContentsMargins(14, 14, 14, 14);
    skillLayout->setSpacing(10);
    auto *skillTitle =
        new QLabel(QStringLiteral("将本地索引能力提供给 Codex、Antigravity 等 Agent"), skillTab);
    skillTitle->setProperty("settingsSectionTitle", true);
    skillLayout->addWidget(skillTitle);
    auto *skillHint = new QLabel(
        QStringLiteral("Skill 只负责调用本地索引和组织研究流程，模型由外部 Agent 自行决定。"
                       "复制路径可直接配置其他 Agent；导出会把完整 Skill 目录复制到指定位置。"),
        skillTab);
    skillHint->setWordWrap(true);
    skillHint->setProperty("settingsHint", true);
    skillLayout->addWidget(skillHint);
    auto *skillPath = new QLineEdit(skillDirectoryPath(), skillTab);
    skillPath->setAccessibleName(QStringLiteral("Skill 路径"));
    skillPath->setReadOnly(true);
    skillPath->setToolTip(skillPath->text());
    auto *copySkillPath = new QPushButton(QStringLiteral("复制 Skill 路径"), skillTab);
    auto *exportSkill = new QPushButton(QStringLiteral("导出 Skill"), skillTab);
    auto *skillActionRow = new QHBoxLayout;
    skillActionRow->addWidget(skillPath, 1);
    skillActionRow->addWidget(copySkillPath);
    skillActionRow->addWidget(exportSkill);
    skillLayout->addLayout(skillActionRow);
    auto *skillStatus = new QLabel(skillTab);
    skillStatus->setWordWrap(true);
    skillStatus->setProperty("settingsSubtitle", true);
    skillLayout->addWidget(skillStatus);
    skillLayout->addStretch(1);
    connect(copySkillPath, &QPushButton::clicked, &dialog, [skillPath, skillStatus] {
        const QString path = skillPath->text().trimmed();
        if (path.isEmpty() || !QDir(path).exists()) {
            skillStatus->setText(QStringLiteral("Skill 目录不存在，请先完成索引 Skill 安装。"));
            return;
        }
        QApplication::clipboard()->setText(path);
        skillStatus->setText(QStringLiteral("Skill 路径已复制到剪贴板。"));
    });
    connect(exportSkill, &QPushButton::clicked, &dialog,
            [this, &dialog, skillPath, skillStatus, exportSkill] {
                const QString source = skillPath->text().trimmed();
                if (source.isEmpty() || !QDir(source).exists()) {
                    skillStatus->setText(QStringLiteral("Skill 目录不存在，无法导出。"));
                    return;
                }
                const QString destination = AiSpaceUi::chooseDirectory(
                    dialog.window(), QStringLiteral("选择 Skill 导出目录"));
                if (destination.isEmpty())
                    return;
                const QString target =
                    QDir(destination).filePath(QStringLiteral("ai-space-index-query"));
                const QString resolvedTarget =
                    QFileInfo(target).exists()
                        ? QFileInfo(target).canonicalFilePath()
                        : QDir(destination).canonicalPath() + "/ai-space-index-query";
                if (pathIsInside(resolvedTarget, QFileInfo(source).canonicalFilePath())) {
                    skillStatus->setText(QStringLiteral("目标目录就是当前 Skill，无需导出。"));
                    return;
                }
                if (QDir(target).exists()) {
                    const auto answer =
                        smartQuestion(&dialog, QStringLiteral("确认覆盖"),
                                      QStringLiteral("目标目录已存在，是否覆盖其中同名文件？"),
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
                    if (answer != QMessageBox::Yes)
                        return;
                }
                exportSkill->setEnabled(false);
                skillStatus->setText(QStringLiteral("正在导出…"));
                const QString runtime = QFileInfo(knowledgeWorkerPath())
                                            .dir()
                                            .filePath(QStringLiteral("knowledge_library.py"));
                auto cancelled = std::make_shared<std::atomic_bool>(false);
                connect(&dialog, &QObject::destroyed, [cancelled] { cancelled->store(true); });
                const auto complete = [exportSkill, skillStatus, target](const QString &error) {
                        exportSkill->setEnabled(true);
                        skillStatus->setText(error.isEmpty()
                                                 ? QStringLiteral("Skill 已导出到：%1").arg(target)
                                                 : QStringLiteral("Skill 导出失败：%1").arg(error));
                };
                const auto failed = [complete] { complete(QStringLiteral("请重试。")); };
                if (!BackgroundTask::run(&dialog, [source, target, runtime, cancelled] {
                        return SkillExport::publish(source, target, runtime, cancelled);
                    }, complete, failed)) failed();
            });
    tabs->addTab(skillTab, QStringLiteral("Skill"));

    auto *providerTab = new QWidget(tabs);
    auto *providerLayout = new QVBoxLayout(providerTab);
    providerLayout->setContentsMargins(14, 14, 14, 14);
    providerLayout->setSpacing(10);
    auto *providerRow = new QHBoxLayout;
    auto *providerEdit = new QLineEdit(m_providerConfig, providerTab);
    providerEdit->setAccessibleName(QStringLiteral("数据源配置文件"));
    providerEdit->setPlaceholderText(QStringLiteral("可选：Command / HTTP / D-Bus Provider JSON"));
    auto *browseProvider = new QPushButton(QStringLiteral("选择…"), providerTab);
    auto *editProvider = new QPushButton(QStringLiteral("编辑 JSON…"), providerTab);
    providerRow->addWidget(new QLabel(QStringLiteral("外部数据源："), providerTab));
    providerRow->addWidget(providerEdit, 1);
    providerRow->addWidget(browseProvider);
    providerRow->addWidget(editProvider);
    providerLayout->addLayout(providerRow);
    auto *hint =
        new QLabel(QStringLiteral("支持：PDF、DOCX、PPTX、XLSX、ODF、文本、图片 OCR；"
                                  "ET/XLS 优先只读解析，DOC/PPT/WPS/DPS 使用兼容文本提取。"),
                   providerTab);
    hint->setWordWrap(true);
    hint->setProperty("settingsHint", true);
    providerLayout->addWidget(hint);
    providerLayout->addStretch(1);
    tabs->addTab(providerTab, QStringLiteral("数据源"));

    connect(addRoot, &QPushButton::clicked, &dialog, [&dialog, rootList] {
        const QString path =
            AiSpaceUi::chooseDirectory(dialog.window(), QStringLiteral("选择索引目录"));
        if (!path.isEmpty()) {
            const QList<QListWidgetItem *> found = rootList->findItems(path, Qt::MatchExactly);
            if (found.isEmpty())
                rootList->addItem(path);
        }
    });
    connect(removeRoot, &QPushButton::clicked, &dialog,
            [rootList] { qDeleteAll(rootList->selectedItems()); });
    connect(addExclude, &QPushButton::clicked, &dialog, [&dialog, rootList, excludeList] {
        const QString path =
            AiSpaceUi::chooseDirectory(dialog.window(), QStringLiteral("选择要排除的文件夹"));
        if (path.isEmpty())
            return;
        const QString clean = normalizedPath(path);
        bool insideRoot = false;
        bool equalsRoot = false;
        for (int row = 0; row < rootList->count(); ++row) {
            const QString root = normalizedPath(rootList->item(row)->text());
            insideRoot = insideRoot || pathIsInside(clean, root);
            equalsRoot = equalsRoot || clean == root;
        }
        if (!insideRoot || equalsRoot) {
            smartInformation(&dialog, QStringLiteral("不能添加"),
                             equalsRoot
                                 ? QStringLiteral("如需取消整个根目录，请从“索引目录”中移除。")
                                 : QStringLiteral("排除文件夹必须位于已配置的索引目录内。"));
            return;
        }
        if (excludeList->findItems(clean, Qt::MatchExactly).isEmpty())
            excludeList->addItem(clean);
    });
    connect(restoreExclude, &QPushButton::clicked, &dialog,
            [excludeList] { qDeleteAll(excludeList->selectedItems()); });
    connect(restoreHidden, &QPushButton::clicked, &dialog,
            [hiddenList] { qDeleteAll(hiddenList->selectedItems()); });
    auto setFormatChecks = [](QListWidget *list, Qt::CheckState state) {
        for (int row = 0; row < list->count(); ++row)
            list->item(row)->setCheckState(state);
    };
    connect(indexSelectAll, &QPushButton::clicked, &dialog,
            [indexFormatList, setFormatChecks] { setFormatChecks(indexFormatList, Qt::Checked); });
    connect(indexClear, &QPushButton::clicked, &dialog, [indexFormatList, setFormatChecks] {
        setFormatChecks(indexFormatList, Qt::Unchecked);
    });
    connect(indexSelectCommon, &QPushButton::clicked, &dialog, [indexFormatList] {
        const QSet<QString> common{
            QStringLiteral("pdf"), QStringLiteral("docx"), QStringLiteral("doc"),
            QStringLiteral("wps"), QStringLiteral("pptx"), QStringLiteral("ppt"),
            QStringLiteral("dps"), QStringLiteral("xlsx"), QStringLiteral("xls"),
            QStringLiteral("et"),  QStringLiteral("txt"),  QStringLiteral("md"),
            QStringLiteral("csv"), QStringLiteral("jpg"),  QStringLiteral("jpeg"),
            QStringLiteral("png")};
        for (int row = 0; row < indexFormatList->count(); ++row) {
            QListWidgetItem *item = indexFormatList->item(row);
            item->setCheckState(
                common.contains(item->data(Qt::UserRole).toString()) ? Qt::Checked : Qt::Unchecked);
        }
    });
    connect(visibleSelectAll, &QPushButton::clicked, &dialog, [visibleFormatList, setFormatChecks] {
        setFormatChecks(visibleFormatList, Qt::Checked);
    });
    connect(visibleClear, &QPushButton::clicked, &dialog, [visibleFormatList, setFormatChecks] {
        setFormatChecks(visibleFormatList, Qt::Unchecked);
    });
    connect(visibleSelectIndexed, &QPushButton::clicked, &dialog,
            [indexFormatList, visibleFormatList] {
                for (int row = 0; row < visibleFormatList->count(); ++row)
                    visibleFormatList->item(row)->setCheckState(
                        indexFormatList->item(row)->checkState());
            });
    connect(browseProvider, &QPushButton::clicked, &dialog, [&dialog, providerEdit] {
        const QString path = AiSpaceUi::chooseFile(
            dialog.window(), QStringLiteral("选择 Provider 配置"),
            QFileInfo(providerEdit->text()).absolutePath(), QStringLiteral("JSON (*.json)"));
        if (!path.isEmpty())
            providerEdit->setText(path);
    });
    connect(editProvider, &QPushButton::clicked, &dialog, [this, &dialog, providerEdit] {
        QString path = providerEdit->text().trimmed();
        if (path.isEmpty())
            path = providerConfigPath();
        QFile source(path);
        QByteArray value;
        if (source.open(QIODevice::ReadOnly))
            value = source.readAll();
        if (value.trimmed().isEmpty()) {
            value = QByteArray(R"({
  "providers": [
    {
      "name": "本地命令示例",
      "enabled": false,
      "type": "command",
      "program": "/path/to/provider",
      "arguments": [],
      "timeout": 30,
      "limit": 5000
    },
    {
      "name": "HTTP API 示例",
      "enabled": false,
      "type": "http",
      "url": "http://127.0.0.1:8080/search",
      "tokenEnv": "UKUI_FENCES_PROVIDER_TOKEN"
    },
    {
      "name": "D-Bus 示例",
      "enabled": false,
      "type": "dbus",
      "service": "org.example.Search",
      "objectPath": "/org/example/Search",
      "method": "org.example.Search.queryJson"
    }
  ]
})");
        }
        QDialog editor(&dialog);
        editor.setWindowTitle(QStringLiteral("Provider JSON 配置"));
        editor.resize(720, 540);
        auto *editorLayout = new QVBoxLayout(&editor);
        auto *textEdit = new QPlainTextEdit(QString::fromUtf8(value), &editor);
        textEdit->setLineWrapMode(QPlainTextEdit::NoWrap);
        editorLayout->addWidget(textEdit, 1);
        auto *editorButtons =
            new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &editor);
        editorLayout->addWidget(editorButtons);
        editorButtons->button(QDialogButtonBox::Save)->setText(QStringLiteral("保存"));
        editorButtons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
        editor.setObjectName("providerConfigEditor");
        AiSpaceUi::styleSheetDialog(&editor, m_themeMode == 2);
        connect(editorButtons, &QDialogButtonBox::rejected, &editor, &QDialog::reject);
        connect(editorButtons, &QDialogButtonBox::accepted, &editor,
                [&editor, textEdit, path, providerEdit] {
                    QJsonParseError parseError;
                    const QByteArray bytes = textEdit->toPlainText().toUtf8();
                    const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
                    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
                        smartWarning(&editor, QStringLiteral("JSON 无效"),
                                     parseError.errorString());
                        return;
                    }
                    QDir().mkpath(QFileInfo(path).absolutePath());
                    QSaveFile output(path);
                    if (!output.open(QIODevice::WriteOnly) ||
                        output.write(document.toJson(QJsonDocument::Indented)) < 0 ||
                        !output.commit()) {
                        smartWarning(&editor, QStringLiteral("保存失败"), path);
                        return;
                    }
                    providerEdit->setText(path);
                    editor.accept();
                });
        editor.exec();
    });

    connect(saveButton, &QPushButton::clicked, &dialog, [=, &dialog] {
        if (m_libraryJobBusy) {
            smartInformation(this, QStringLiteral("任务正在运行"),
                             QStringLiteral("请先暂停建库，再保存资料和索引设置。"));
            return;
        }
        QStringList roots;
        for (int i = 0; i < rootList->count(); ++i) {
            const QString path = rootList->item(i)->text();
            if (QDir(path).exists() && !roots.contains(path))
                roots << path;
        }
        if (roots.isEmpty()) {
            smartInformation(this, QStringLiteral("AI空间"),
                             QStringLiteral("至少需要保留一个可访问的索引目录。"));
            return;
        }
        QStringList excludedFolders;
        for (int row = 0; row < excludeList->count(); ++row) {
            const QString path = normalizedPath(excludeList->item(row)->text());
            // Detached/missing roots must not silently discard a user's rule.
            if (!excludedFolders.contains(path))
                excludedFolders << path;
        }
        std::sort(
            excludedFolders.begin(), excludedFolders.end(),
            [](const QString &left, const QString &right) { return left.size() < right.size(); });
        QStringList compactExcluded;
        for (const QString &path : excludedFolders) {
            bool alreadyCovered = false;
            for (const QString &parent : compactExcluded)
                alreadyCovered = alreadyCovered || pathIsInside(path, parent);
            if (!alreadyCovered)
                compactExcluded << path;
        }
        excludedFolders = compactExcluded;
        QStringList hiddenFolders;
        for (int row = 0; row < hiddenList->count(); ++row) {
            const QString path = normalizedPath(hiddenList->item(row)->text());
            if (!path.isEmpty() && !hiddenFolders.contains(path))
                hiddenFolders << path;
        }
        auto checkedFormats = [](QListWidget *list, bool *noneSelected) {
            QStringList result;
            for (int row = 0; row < list->count(); ++row) {
                QListWidgetItem *item = list->item(row);
                if (item->checkState() == Qt::Checked)
                    result << item->data(Qt::UserRole).toString();
            }
            *noneSelected = result.isEmpty();
            if (result.size() == list->count())
                result.clear(); // Empty is the backward-compatible "all formats" value.
            return result;
        };
        bool noIndexFormats = false;
        bool noVisibleFormats = false;
        const QStringList indexedExtensions = checkedFormats(indexFormatList, &noIndexFormats);
        const QStringList visibleExtensions = checkedFormats(visibleFormatList, &noVisibleFormats);
        if (noIndexFormats || noVisibleFormats) {
            smartInformation(this, QStringLiteral("AI空间"),
                             noIndexFormats ? QStringLiteral("索引格式至少需要保留一项。")
                                            : QStringLiteral("匹配文件显示格式至少需要保留一项。"));
            return;
        }
        if (cloudOcrEnabled->isChecked() && cloudOcrApiKey->text().trimmed().isEmpty()) {
            smartInformation(this, QStringLiteral("云端 OCR"),
                             QStringLiteral("启用阿里视觉 OCR 加速需要填写 DashScope API Key。"));
            return;
        }
        QJsonObject nextCloudCfg = loadCloudOcrConfig();
        nextCloudCfg.insert(QStringLiteral("enabled"), cloudOcrEnabled->isChecked());
        nextCloudCfg.insert(QStringLiteral("api_key"), cloudOcrApiKey->text().trimmed());
        const QString baseUrl = cloudOcrBaseUrl->text().trimmed();
        nextCloudCfg.insert(
            QStringLiteral("base_url"),
            baseUrl.isEmpty() ? QStringLiteral("https://dashscope.aliyuncs.com/compatible-mode/v1")
                              : baseUrl);
        const QString modelName = cloudOcrModel->currentText().trimmed();
        nextCloudCfg.insert(QStringLiteral("model"),
                            modelName.isEmpty() ? QStringLiteral("qwen-vl-ocr") : modelName);
        nextCloudCfg.insert(QStringLiteral("mode"), cloudOcrMode->currentData().toString());
        nextCloudCfg.insert(QStringLiteral("scope"), cloudOcrScope->text().trimmed());
        nextCloudCfg.insert(QStringLiteral("max_pages"), cloudOcrMaxPages->value());
        nextCloudCfg.insert(QStringLiteral("max_tokens"), cloudOcrMaxTokens->value());
        nextCloudCfg.insert(QStringLiteral("min_bytes"), cloudOcrMinKiB->value() * 1024);
        nextCloudCfg.insert(QStringLiteral("workers"), cloudOcrWorkers->value());
        nextCloudCfg.insert(QStringLiteral("cache_only_local"), cloudOcrCacheOnly->isChecked());
        nextCloudCfg.insert(QStringLiteral("disable_thinking"),
                            cloudOcrDisableThinking->isChecked());
        const bool writeCloudOcr = cloudOcrEnabled->isChecked() ||
                                   !cloudOcrApiKey->text().trimmed().isEmpty() ||
                                   QFileInfo::exists(cloudOcrConfigPath());
        const bool excludeChanged = excludedFolders != m_excludedFolders;
        const bool hiddenChanged = hiddenFolders != m_hiddenFolders;
        const bool visibleFormatsChanged = visibleExtensions != m_visibleExtensions;
        const bool indexInputsChanged = roots != m_roots || excludeChanged ||
                                        indexedExtensions != m_indexedExtensions ||
                                        providerEdit->text().trimmed() != m_providerConfig;
        const QStringList previousRoots = m_roots;
        const QStringList previousExcluded = m_excludedFolders;
        const QStringList previousHidden = m_hiddenFolders;
        const QStringList previousIndexed = m_indexedExtensions;
        const QStringList previousVisible = m_visibleExtensions;
        const int previousIndexMode = m_indexMode;
        const int previousInterval = m_indexIntervalMinutes;
        const int previousTheme = m_themeMode;
        const int previousOpacity = m_customOpacity;
        const bool previousCustomColors = m_customColorsEnabled;
        const bool previousAutoStart = m_autoStart;
        const int previousChunk = m_knowledgeChunkSize;
        const int previousOverlap = m_knowledgeOverlap;
        const QString previousProvider = m_providerConfig;
        const QString previousProviderDigest = m_providerApprovedDigest;
        auto restoreMembers = [&] {
            m_roots = previousRoots;
            m_excludedFolders = previousExcluded;
            m_hiddenFolders = previousHidden;
            m_indexedExtensions = previousIndexed;
            m_visibleExtensions = previousVisible;
            m_indexMode = previousIndexMode;
            m_indexIntervalMinutes = previousInterval;
            m_themeMode = previousTheme;
            m_customOpacity = previousOpacity;
            m_customColorsEnabled = previousCustomColors;
            m_knowledgeChunkSize = previousChunk;
            m_knowledgeOverlap = previousOverlap;
            m_providerConfig = previousProvider;
            m_providerApprovedDigest = previousProviderDigest;
        };
        m_roots = roots;
        m_excludedFolders = excludedFolders;
        m_hiddenFolders = hiddenFolders;
        m_indexedExtensions = indexedExtensions;
        m_visibleExtensions = visibleExtensions;
        m_indexMode = indexMode->currentData().toInt();
        m_indexIntervalMinutes = interval->value();
        m_themeMode = themeMode->currentData().toInt();
        m_customOpacity = 100;
        m_customColorsEnabled = false;
        m_knowledgeChunkSize = knowledgeChunkSize->value();
        m_knowledgeOverlap = qMin(knowledgeOverlap->value(), m_knowledgeChunkSize / 3);
        if (m_providerConfig != providerEdit->text().trimmed())
            m_providerApprovedDigest.clear();
        m_providerConfig = providerEdit->text().trimmed();
        if (!saveSettings()) {
            restoreMembers();
            const auto issue = QStringLiteral("部分设置未能写入磁盘，请检查权限或可用空间后重试。未启动索引或建库。");
            dialog.setProperty("settingsIssue", issue);
            smartWarning(&dialog, QStringLiteral("保存失败"), issue);
            return;
        }
        if (m_autoStart != autoStart->isChecked()) {
            setAutoStart(autoStart->isChecked());
            if (m_autoStart != autoStart->isChecked()) {
                restoreMembers();
                const bool rolledBack = saveSettings();
                const auto issue = rolledBack
                                       ? QStringLiteral("登录启动设置未保存，请检查配置目录权限。")
                                       : QStringLiteral("登录启动设置未保存，且回滚已写入的配置失败，请检查配置目录权限或可用空间。");
                dialog.setProperty("settingsIssue", issue);
                if (!rolledBack)
                    smartWarning(&dialog, QStringLiteral("保存失败"), issue);
                return;
            }
        }
        if (writeCloudOcr && !saveCloudOcrConfig(nextCloudCfg)) {
            restoreMembers();
            bool rolledBack = true;
            if (m_autoStart != previousAutoStart) {
                setAutoStart(previousAutoStart);
                rolledBack = (m_autoStart == previousAutoStart);
            } else {
                rolledBack = saveSettings();
            }
            const auto issue = rolledBack
                                   ? QStringLiteral("云端 OCR 配置未保存。请检查配置目录权限和可用空间后重试。")
                                   : QStringLiteral("云端 OCR 配置未保存，且回滚先前的常规配置失败。请检查配置目录权限和可用空间后重试。");
            dialog.setProperty("settingsIssue", issue);
            smartWarning(&dialog, QStringLiteral("保存失败"), issue);
            return;
        }
        refreshFilterCache();
        if (m_libraryJobBusy)
            stopIdleFullIndex();
        m_entries.erase(std::remove_if(m_entries.begin(), m_entries.end(),
                                       [this](const SmartSpaceEntry &entry) {
                                           return pathExcluded(entry.path);
                                       }),
                        m_entries.end());
        configureIndexScheduling();
        applyTheme();
        if (syncKylin->isChecked()) {
            QDBusInterface indexService(QStringLiteral("com.ukui.search.fileindex.service"),
                                        QStringLiteral("/org/ukui/search/fileindex"),
                                        QStringLiteral("org.ukui.search.fileindex"),
                                        QDBusConnection::sessionBus());
            if (indexService.isValid()) {
                for (const QString &root : m_roots)
                    indexService.asyncCall(QStringLiteral("appendSearchDir"), root);
            }
        }
        rebuildWatches();
        if (excludeChanged || visibleFormatsChanged || hiddenChanged)
            updateResults(true);
        if (indexNow->isChecked()) {
            QTimer::singleShot(0, this, [this] {
                setSettingsViewVisible(false);
                startIndexing();
            });
        } else if (indexInputsChanged) {
            m_statusLabel->setText(
                QStringLiteral("索引设置已保存 · 未自动扫描，点击底部“增量”后生效"));
        }
        if (buildKnowledgeNow->isChecked())
            QTimer::singleShot(0, this, [this] {
                setSettingsViewVisible(false);
                startKnowledgeBuild();
            });
        indexNow->setChecked(false);
        buildKnowledgeNow->setChecked(false);
        dialog.setProperty("settingsIssue", QString());
        dialog.setProperty("settingsDirty", false);
        QTimer::singleShot(0, this, [this] { setSettingsViewVisible(false); });
    });
    styleModernCombos(form);
    if (LquiSettings::buildingForm()) {
        // The bridge owns a hidden form, independent of the main window. Track
        // actual inputs only: tab selection and status/preview updates are not edits.
        form->setProperty("settingsCommit", "primarySettingsButton");
        form->setProperty("lquiDiscardOnLeave", true);
        const auto edited = [form] {
            form->setProperty("settingsDirty", true);
            form->setProperty("settingsIssue", QString());
        };
        for (auto *w : form->findChildren<QCheckBox *>())
            connect(w, &QCheckBox::toggled, form, edited);
        for (auto *w : form->findChildren<QSpinBox *>())
            connect(w, qOverload<int>(&QSpinBox::valueChanged), form, edited);
        for (auto *w : form->findChildren<QComboBox *>())
            connect(w, &QComboBox::currentTextChanged, form, edited);
        for (auto *w : form->findChildren<QLineEdit *>()) {
            if (!w->isReadOnly() && !qobject_cast<QAbstractSpinBox *>(w->parentWidget()) &&
                !qobject_cast<QComboBox *>(w->parentWidget()))
                connect(w, &QLineEdit::textChanged, form, edited);
        }
        for (auto *list : {rootList, excludeList, hiddenList, indexFormatList, visibleFormatList}) {
            connect(list->model(), &QAbstractItemModel::rowsInserted, form, edited);
            connect(list->model(), &QAbstractItemModel::rowsRemoved, form, edited);
            connect(list->model(), &QAbstractItemModel::modelReset, form, edited);
            connect(list, &QListWidget::itemChanged, form, edited);
        }
    }
    return form;
}
