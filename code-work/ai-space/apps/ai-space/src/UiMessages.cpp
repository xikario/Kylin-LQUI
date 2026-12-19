#include "UiMessages.h"
#include "WindowCornerFallback.h"
#include <QFileDialog>
#include <QFileInfo>
#include <QPainter>
#include <QMouseEvent>
#include <QScreen>
#include <QLibraryInfo>
#include <QTranslator>
#include <QToolButton>
#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>
#include <QVector>
namespace AiSpaceUi
{
namespace
{
// A translucent QDialog does not reliably paint its QSS background under
// Qt 5 (notably on UKUI). Paint the rounded client area before its children.
class SheetBackground final : public QObject
{
  public:
    SheetBackground(QDialog *dialog, QColor fill, QColor stroke)
        : QObject(dialog), m_fill(fill), m_stroke(stroke)
    {
        dialog->installEventFilter(this);
    }

  protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::Paint) {
            auto *dialog = static_cast<QDialog *>(object);
            QPainter p(dialog);
            p.setRenderHint(QPainter::Antialiasing);
            p.setCompositionMode(QPainter::CompositionMode_Source);
            p.fillRect(dialog->rect(), Qt::transparent);
            p.setBrush(m_fill);
            p.setPen(m_stroke);
            p.drawRoundedRect(QRectF(dialog->rect()).adjusted(.5, .5, -.5, -.5), 16, 16);
            return true;
        }
        return false;
    }

  private:
    QColor m_fill, m_stroke;
};

class SheetTitle final : public QLabel
{
  public:
    explicit SheetTitle(QDialog *dialog) : QLabel(dialog->windowTitle(), dialog)
    {
        setTextFormat(Qt::PlainText);
        setObjectName("sheetTitle");
        setWordWrap(true);
    }

  protected:
    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton) {
            m_offset = e->globalPos() - window()->pos();
            m_dragging = true;
        }
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (m_dragging && (e->buttons() & Qt::LeftButton))
            window()->move(e->globalPos() - m_offset);
    }
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton)
            m_dragging = false;
    }

  private:
    QPoint m_offset;
    bool m_dragging = false;
};

bool lightSurface(QWidget *parent)
{
    return !parent || parent->palette().color(QPalette::WindowText).lightness() < 128;
}

QString selectPath(QWidget *parent, const QString &title, const QString &path,
                   const QString &filter, bool directory, bool save)
{
    // The owner may be a hidden settings page. Keep the built-in Qt file
    // model and keyboard navigation, but avoid mixing OEM and English chrome.
    QTranslator translations;
    const auto localePath = QLibraryInfo::location(QLibraryInfo::TranslationsPath);
    if (translations.load("qtbase_zh_CN", localePath) || translations.load("qt_zh_CN", localePath))
        qApp->installTranslator(&translations);
    QFileDialog dialog(parent);
    dialog.setOption(QFileDialog::DontUseNativeDialog);
    dialog.setWindowTitle(title);
    dialog.setObjectName("smartPathDialog");
    dialog.setFileMode(directory ? QFileDialog::Directory
                       : save    ? QFileDialog::AnyFile
                                 : QFileDialog::ExistingFile);
    dialog.setOption(QFileDialog::ShowDirsOnly, directory);
    dialog.setAcceptMode(save ? QFileDialog::AcceptSave : QFileDialog::AcceptOpen);
    if (!filter.isEmpty())
        dialog.setNameFilter(filter);
    if (!path.isEmpty()) {
        const QFileInfo info(path);
        dialog.setDirectory(info.isDir() ? path : info.absolutePath());
        if (save && !info.isDir())
            dialog.selectFile(info.fileName());
    }
    if (directory)
        dialog.setNameFilter(QStringLiteral("所有文件夹 (*)"));
    dialog.resize(780, 520);
    dialog.setLabelText(QFileDialog::LookIn, QStringLiteral("位置"));
    dialog.setLabelText(QFileDialog::FileName,
                        directory ? QStringLiteral("文件夹") : QStringLiteral("文件名"));
    dialog.setLabelText(QFileDialog::FileType, QStringLiteral("文件类型"));
    dialog.setLabelText(QFileDialog::Accept, save        ? QStringLiteral("保存")
                                             : directory ? QStringLiteral("选择文件夹")
                                                         : QStringLiteral("打开"));
    dialog.setLabelText(QFileDialog::Reject, QStringLiteral("取消"));
    styleSheetDialog(&dialog, lightSurface(parent));
    if (dialog.exec() != QDialog::Accepted)
        return {};
    return dialog.selectedFiles().value(0);
}
} // namespace

QString chooseDirectory(QWidget *parent, const QString &title, const QString &path)
{
    return selectPath(parent, title, path, {}, true, false);
}
QString chooseFile(QWidget *parent, const QString &title, const QString &path,
                   const QString &filter, bool save)
{
    return selectPath(parent, title, path, filter, false, save);
}

void styleSheetDialog(QDialog *dialog, bool light, bool resizable)
{
    dialog->setWindowFlag(Qt::FramelessWindowHint);
    dialog->setAttribute(Qt::WA_TranslucentBackground);
    installWindowCornerFallback(dialog, 16);
    dialog->setSizeGripEnabled(resizable);
    const QString bg = light ? "#f5f6f8" : "#19232f", fg = light ? "#1d2633" : "#edf3fa";
    const QString field = light ? "#ffffff" : "#223041", edge = light ? "#d7dce4" : "#425367";
    new SheetBackground(dialog, QColor(bg), QColor(edge));
    QPalette palette = dialog->palette();
    palette.setColor(QPalette::Window, QColor(bg));
    palette.setColor(QPalette::Base, QColor(field));
    for (auto role : {QPalette::WindowText, QPalette::ButtonText, QPalette::Text})
        palette.setColor(role, QColor(fg));
    dialog->setPalette(palette);
    dialog->setStyleSheet(
        dialog->styleSheet() +
        QStringLiteral(
            "QDialog#%1{background:transparent;color:%3;border:0;}"
            "QLabel{color:%3;background:transparent;} "
            "QLabel#sheetTitle{font-size:17px;font-weight:600;}"
            "QLineEdit,QPlainTextEdit,QSpinBox,QComboBox,QListView,QTreeView{background:%4;color:%"
            "3;"
            "border:1px solid "
            "%5;border-radius:8px;selection-background-color:#1866c5;selection-color:white;}"
            "QLineEdit,QSpinBox,QComboBox{padding:5px 8px;}"
            "QPushButton{color:%3;background:%4;border:1px solid %5;padding:7px "
            "14px;border-radius:8px;}"
            "QPushButton:focus,QPushButton:hover{border-color:#3689ee;}"
            "QPushButton:disabled{color:#8290a5;background:%2;}"
            "QToolButton{color:%3;background:transparent;border:0;border-radius:6px;padding:4px;}"
            "QToolButton:hover{background:rgba(120,150,190,45);}"
            "QScrollBar{background:%2;border:0;}QScrollBar:horizontal{height:9px;}QScrollBar:"
            "vertical{width:9px;}"
            "QScrollBar::handle{background:#798b9f;border-radius:4px;min-height:18px;min-width:"
            "18px;}"
            "QScrollBar::add-line,QScrollBar::sub-line{width:0;height:0;}"
            "QScrollBar::add-page,QScrollBar::sub-page{background:transparent;}"
            "QHeaderView{background:%4;border:0;}QHeaderView::section{background:%4;color:%3;"
            "border:0;padding:5px;}")
            .arg(dialog->objectName(), bg, fg, field, edge));
    auto *header = new QWidget(dialog);
    auto *line = new QHBoxLayout(header);
    line->setContentsMargins(18, 12, 12, 4);
    line->addWidget(new SheetTitle(dialog), 1);
    auto *close = new QToolButton(header);
    close->setAccessibleName(QStringLiteral("关闭"));
    close->setText(QStringLiteral("×"));
    close->setFixedSize(30, 30);
    close->setStyleSheet(QStringLiteral("font-size:19px;"));
    QObject::connect(close, &QToolButton::clicked, dialog, &QDialog::close);
    line->addWidget(close);
    if (auto *layout = dialog->layout())
        layout->setMenuBar(header);
    if (auto *buttons = dialog->findChild<QDialogButtonBox *>()) {
        for (auto *button : buttons->buttons())
            button->setIcon(QIcon());
    }
}

namespace
{
struct MessageChoice {
    int value;
    QString caption;
    QDialogButtonBox::ButtonRole role;
};

int messageDialog(QWidget *parent, const QString &title, const QString &text,
                  QMessageBox::Icon icon, const QVector<MessageChoice> &choices, int defaultButton,
                  int cancelButton)
{
    QDialog dialog(parent, Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
    dialog.setObjectName("smartSpaceMessage");
    dialog.setWindowTitle(title);
    dialog.setWindowIcon(qApp->windowIcon());
    const QColor inherited =
        parent ? parent->palette().color(QPalette::WindowText) : QColor("#0f172a");
    const bool dark = inherited.lightness() > 128;
    const QString bg = dark ? "#19232f" : "#f5f6f8";
    const QString fg = dark ? "#f1f5f9" : "#0f172a";
    const QString border = dark ? "#26354d" : "#cbd5e1";
    const QString button = dark ? "#1e293b" : "#f1f5f9";
    const QString accent = dark ? "#86b7ff" : "#1461c1";
    QPalette pal = dialog.palette();
    pal.setColor(QPalette::Window, QColor(bg));
    pal.setColor(QPalette::WindowText, QColor(fg));
    pal.setColor(QPalette::ButtonText, QColor(fg));
    dialog.setPalette(pal);
    dialog.setStyleSheet(
        QStringLiteral(
            "QDialog#smartSpaceMessage { background: %1; color: %2; }"
            "QDialog#smartSpaceMessage QLabel { color: %2; background: transparent; "
            "font-size: 14px; }"
            "QDialog#smartSpaceMessage QPushButton { color: %2; background: %3; border: "
            "1px solid %4;"
            "border-radius: 8px; padding: 7px 18px; min-width: 64px; font-weight: 500; }"
            "QDialog#smartSpaceMessage QPushButton:focus, QDialog#smartSpaceMessage "
            "QPushButton:hover {"
            "border: 1px solid %5; }"
            "QDialog#smartSpaceMessage QPushButton[positive=true]{background:#155fbf;color:white;}")
            .arg(bg, fg, button, border, accent));
    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(24, 22, 24, 20);
    auto *row = new QHBoxLayout;
    row->setSpacing(16);
    auto *label = new QLabel(text, &dialog);
    label->setObjectName("smartMessageText");
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setMinimumWidth(380);
    row->addWidget(label, 1);
    layout->addLayout(row);
    layout->addSpacing(18);
    auto *box = new QDialogButtonBox(&dialog);
    layout->addWidget(box);
    int result = cancelButton;
    for (const auto &choice : choices) {
        auto *buttonWidget = box->addButton(choice.caption, choice.role);
        buttonWidget->setProperty("messageChoice", choice.value);
        buttonWidget->setProperty("positive", choice.role == QDialogButtonBox::AcceptRole);
        buttonWidget->setDefault(choice.value == defaultButton);
        if (choice.value == defaultButton)
            buttonWidget->setFocus();
        QObject::connect(buttonWidget, &QPushButton::clicked, &dialog, [&dialog, &result, choice] {
            result = choice.value;
            dialog.accept();
        });
    }
    styleSheetDialog(&dialog, !dark, false);
    if (icon == QMessageBox::Warning || icon == QMessageBox::Critical)
        dialog.findChild<QLabel *>("sheetTitle")
            ->setStyleSheet(dark ? "color:#ffc7a8;" : "color:#994312;");
    dialog.resize(520, dialog.sizeHint().height());
    dialog.exec();
    return result;
}
} // namespace

QMessageBox::StandardButton smartMessage(QWidget *parent, const QString &title, const QString &text,
                                         QMessageBox::Icon icon,
                                         QMessageBox::StandardButtons buttons,
                                         QMessageBox::StandardButton defaultButton)
{
    QVector<MessageChoice> choices;
    for (auto choice : {QMessageBox::Yes, QMessageBox::No, QMessageBox::Ok, QMessageBox::Cancel}) {
        if (!buttons.testFlag(choice))
            continue;
        const bool startsTask =
            title == QStringLiteral("快速全量索引") || title == QStringLiteral("OCR 检测与补全");
        const QString caption = choice == QMessageBox::Yes  ? (startsTask ? "开始" : "确定")
                                : choice == QMessageBox::Ok ? "确定"
                                                            : "取消";
        choices.append({int(choice), caption,
                        choice == QMessageBox::Yes || choice == QMessageBox::Ok
                            ? QDialogButtonBox::AcceptRole
                            : QDialogButtonBox::RejectRole});
    }
    return static_cast<QMessageBox::StandardButton>(messageDialog(
        parent, title, text, icon, choices, int(defaultButton), int(QMessageBox::Cancel)));
}

TaskCloseChoice smartTaskClose(QWidget *parent)
{
    return static_cast<TaskCloseChoice>(messageDialog(
        parent, QStringLiteral("建库任务正在运行"),
        QStringLiteral("可以保留后台任务，或先暂停并保存已完成内容后退出。"), QMessageBox::Question,
        {{int(TaskCloseChoice::Background), QStringLiteral("最小化并继续"),
          QDialogButtonBox::AcceptRole},
         {int(TaskCloseChoice::PauseAndQuit), QStringLiteral("暂停并退出"),
          QDialogButtonBox::DestructiveRole},
         {int(TaskCloseChoice::Cancel), QStringLiteral("取消"), QDialogButtonBox::RejectRole}},
        int(TaskCloseChoice::Cancel), int(TaskCloseChoice::Cancel)));
}
QMessageBox::StandardButton smartQuestion(QWidget *p, const QString &title, const QString &text,
                                          QMessageBox::StandardButtons buttons,
                                          QMessageBox::StandardButton defaultButton)
{
    return smartMessage(p, title, text, QMessageBox::Question, buttons, defaultButton);
}
void smartInformation(QWidget *p, const QString &title, const QString &text)
{
    smartMessage(p, title, text, QMessageBox::Information, QMessageBox::Ok, QMessageBox::Ok);
}
void smartWarning(QWidget *p, const QString &title, const QString &text)
{
    smartMessage(p, title, text, QMessageBox::Warning, QMessageBox::Ok, QMessageBox::Ok);
}

} // namespace AiSpaceUi
