#include "SettingsDialog.h"
#include "SettingsBridge.h"
#include "StartMenu.h"
#include "ClipboardHistory.h"
#include "../../../shared/desktop-launch/StartIconPreference.h"

#include <QVBoxLayout>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QGroupBox>
#include <QSignalBlocker>
#include <QCheckBox>
#include <QMessageBox>

SettingsDialog::SettingsDialog(StartMenu *menu, QWidget *parent)
    : LiquidDialog::Dialog(parent, Qt::Window|Qt::WindowMinimizeButtonHint|Qt::WindowCloseButtonHint), m_menu(menu)
{
    setObjectName("launcherSettingsDialog");
    setWindowTitle(QString::fromUtf8("开始菜单设置"));
    setMinimumSize(400, 390);
    resize(460,440);
    buildUi();
    loadCurrent();
    if (LquiSettings::buildingForm()) {
        // Clipboard preferences have their own immediate confirmation flow.
        // Only appearance fields belong to the staged form.
        setProperty("settingsCommit", "launcherApply");
        setProperty("lquiDiscardOnLeave", true);
        const auto edited = [this] {
            setProperty("settingsDirty", true);
            setProperty("settingsIssue", QString());
        };
        connect(m_iconCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, edited);
        connect(m_sizeSpin, qOverload<int>(&QSpinBox::valueChanged), this, edited);
        connect(m_fontCombo, &QFontComboBox::currentFontChanged, this, edited);
        m_resetBtn->setText(tr("恢复默认图标和字体"));
    }
}

void SettingsDialog::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(20, 20, 20, 20);
    root->setSpacing(12);

    auto *iconBox = new QGroupBox(tr("开始按钮"), this);
    auto *iconForm = new QFormLayout(iconBox);
    m_iconCombo = new QComboBox(iconBox);
    m_iconCombo->setObjectName("launcherStartIcon");
    m_iconCombo->addItem(tr("经典麒麟（带圆环）"), false);
    m_iconCombo->addItem(tr("麒麟宠物"), true);
    iconForm->addRow(tr("图标样式"), m_iconCombo);
    root->addWidget(iconBox);

    // 字体组
    auto *fontBox = new QGroupBox(QString::fromUtf8("字体"), this);
    fontBox->setObjectName("launcherFontGroup");
    auto *fontForm = new QFormLayout(fontBox);
    m_fontCombo = new QFontComboBox(this);
    m_fontCombo->setObjectName("launcherFont");
    m_fontCombo->setEditable(false);
    m_sizeSpin = new QSpinBox(this);
    m_sizeSpin->setObjectName("launcherFontSize");
    m_sizeSpin->setRange(9, 22);
    m_sizeSpin->setSingleStep(1);
    m_sizeSpin->setSuffix(QString::fromUtf8(" pt"));
    fontForm->addRow(QString::fromUtf8("字体"), m_fontCombo);
    fontForm->addRow(QString::fromUtf8("字号"), m_sizeSpin);
    root->addWidget(fontBox);

    auto *clipBox = new QGroupBox(tr("剪贴板历史"), this);
    auto *clipLayout = new QVBoxLayout(clipBox);
    auto *persist = new QCheckBox(tr("加密保存最近 100 条记录"), clipBox);
    persist->setObjectName("clipboardPersistence");
    persist->setToolTip(tr("从开启后的下一次复制起保存文本和图片，重启后仍可查看。"));
    auto *verify = new QCheckBox(tr("查看历史前验证身份"), clipBox);
    verify->setObjectName("clipboardVerifyIdentity");
    verify->setToolTip(tr("每次打开剪贴板历史或关闭此保护时，验证当前系统账户密码。"));
    auto *status = new QLabel(clipBox);
    status->setObjectName("clipboardStorageStatus");
    status->setWordWrap(true);
    clipLayout->addWidget(persist);
    clipLayout->addWidget(verify);
    clipLayout->addWidget(status);
    root->addWidget(clipBox);

    auto *history = m_menu->m_clipboard;
    const auto refresh = [history, persist, verify, status] {
        persist->setChecked(history->persistent());
        persist->setEnabled(!history->removingKey());
        verify->setChecked(history->protectedView());
        status->setText(history->status().isEmpty()
            ? (history->persistent() ? tr("正在连接系统密钥环…") : tr("仅保存本次会话。开启加密保存后，重启仍可查看新复制的内容。"))
            : history->status());
    };
    connect(history, &ClipboardHistory::stateChanged, this, refresh);
    refresh();
    connect(persist, &QCheckBox::clicked, this, [this, history, refresh](bool enabled) {
        if (enabled) { history->setPersistent(true); return; }
        refresh();
        auto *confirm = LiquidDialog::createMessage(isVisible() ? this : nullptr, tr("关闭加密保存"),
            tr("关闭后将删除本机已保存的剪贴板历史和对应密钥。要继续吗？"),
            QMessageBox::Question, QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        for (auto *button : confirm->findChildren<QPushButton *>())
            if (button->property("messageChoice").toInt() == QMessageBox::Yes)
                button->setText(tr("关闭并删除"));
        confirm->setAttribute(Qt::WA_DeleteOnClose);
        confirm->setWindowFlag(Qt::WindowStaysOnTopHint);
        confirm->setWindowModality(Qt::ApplicationModal);
        connect(confirm, &QDialog::finished, history, [history](int answer) {
            if (answer == QMessageBox::Yes) history->setPersistent(false);
        });
        confirm->open();
    });
    connect(verify, &QCheckBox::clicked, this, [this, history, refresh](bool enabled) {
        if (enabled) {
            if (m_menu->m_clipboardPopup) m_menu->m_clipboardPopup->close();
            history->setProtectedView(true);
        } else {
            refresh();
            m_menu->verifyClipboardIdentity([history] { history->setProtectedView(false); });
        }
    });

    root->addStretch();

    // 按钮区
    auto *btnRow = new QHBoxLayout;
    btnRow->addStretch();
    m_resetBtn = new QPushButton(QString::fromUtf8("恢复默认"), this);
    m_resetBtn->setObjectName("launcherReset");
    m_applyBtn = new QPushButton(QString::fromUtf8("应用"), this);
    m_applyBtn->setObjectName("launcherApply");
    m_applyBtn->setDefault(true);
    m_closeBtn = new QPushButton(QString::fromUtf8("关闭"), this);
    m_closeBtn->setObjectName("launcherClose");
    btnRow->addWidget(m_resetBtn);
    btnRow->addWidget(m_applyBtn);
    btnRow->addWidget(m_closeBtn);
    root->addLayout(btnRow);

    connect(m_applyBtn, &QPushButton::clicked, this, &SettingsDialog::apply);
    connect(m_resetBtn, &QPushButton::clicked, this, &SettingsDialog::reset);
    connect(m_closeBtn, &QPushButton::clicked, this, &QDialog::accept);
}

void SettingsDialog::loadCurrent()
{
    QSettings settings(StartIconPreference::path(), QSettings::IniFormat);
    m_iconCombo->setCurrentIndex(m_iconCombo->findData(StartIconPreference::pet(settings)));
    StartMenuConfig &cfg = StartMenuConfig::instance();
    const QString fam = cfg.fontFamily();
    if (!fam.isEmpty())
        m_fontCombo->setCurrentFont(QFont(fam));
    m_sizeSpin->setValue(cfg.fontSize());
}

void SettingsDialog::apply()
{
    QSettings settings(StartIconPreference::path(), QSettings::IniFormat);
    StartIconPreference::save(settings, m_iconCombo->currentData().toBool());
    StartMenuConfig &cfg = StartMenuConfig::instance();
    const QString family=m_fontCombo->currentFont().family();
    if (settings.status() != QSettings::NoError ||
        !cfg.setAppearance(Skin::EcoLiquid,family,m_sizeSpin->value(),cfg.panelOpacity())) {
        setProperty("settingsIssue", tr("部分外观设置未保存，请检查配置目录权限后重试。"));
        return;
    }
    setProperty("settingsIssue", QString());
    setProperty("settingsDirty", false);
    m_menu->applyFont(family,m_sizeSpin->value());
}

void SettingsDialog::reset()
{
    m_iconCombo->setCurrentIndex(0);
    m_fontCombo->setCurrentFont(QFont("sans-serif"));
    m_sizeSpin->setValue(14);
    if (!property("settingsCommit").isValid()) apply();
}
