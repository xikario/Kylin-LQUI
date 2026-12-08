#pragma once
#include <QString>
#include <functional>
class QWidget;
void showCommandCodeEndpoint(QWidget *owner,const QString &selectedModel,
                             const std::function<bool(const QString &)> &onSaved,
                             const QString &configDirectory={});
