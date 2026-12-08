#pragma once
#include <QColor>
#include <QIcon>
#include <QImage>

QIcon stationIcon(const QString &name, const QColor &ink = {});
QIcon stationIcon(const QImage &source);
