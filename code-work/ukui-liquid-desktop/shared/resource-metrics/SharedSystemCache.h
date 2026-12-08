#pragma once
#include <QByteArray>
#include <QString>

// CPU and memory are public kernel counters. Open both per-session slots only
// on a private tmpfs. Other platforms keep the existing D-Bus read path.
namespace SharedSystemCache {
QString identity();
QByteArray read(const QString &name, qint64 now, qint64 lifetime);
}
