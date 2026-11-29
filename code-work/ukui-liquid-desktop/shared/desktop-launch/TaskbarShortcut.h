#pragma once

#include <QString>
#include <functional>

class QObject;

namespace TaskbarShortcut {
bool isApplication(const QString &path);
void pin(const QString &path, QObject *context, std::function<void()> onError);
}
