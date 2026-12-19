#pragma once
#include <QMessageBox>
namespace AiSpaceUi
{
// Owned dialogs share the application chrome, independent of the host desktop theme.
void styleSheetDialog(QDialog *dialog, bool light, bool resizable = true);
QString chooseDirectory(QWidget *parent, const QString &title, const QString &path = {});
QString chooseFile(QWidget *parent, const QString &title, const QString &path,
                   const QString &filter, bool save = false);
enum class TaskCloseChoice { Cancel, Background, PauseAndQuit };
TaskCloseChoice smartTaskClose(QWidget *parent);
QMessageBox::StandardButton smartQuestion(QWidget *parent, const QString &title,
                                          const QString &text, QMessageBox::StandardButtons buttons,
                                          QMessageBox::StandardButton defaultButton);
void smartInformation(QWidget *parent, const QString &title, const QString &text);
void smartWarning(QWidget *parent, const QString &title, const QString &text);
} // namespace AiSpaceUi
