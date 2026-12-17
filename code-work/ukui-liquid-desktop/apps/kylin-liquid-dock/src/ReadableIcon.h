#pragma once
#include <QImage>
#include <QPixmap>
#include <QRgb>

// Symbolic icons from a light UKUI theme arrive near-black. Brighten only dark
// near-gray pixels so battery green lightning and notification red badges stay.
inline QImage readableIconImage(QImage image)
{
    if (image.isNull())
        return image;
    image = image.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < image.height(); ++y) {
        auto *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const QRgb color = line[x];
            const int high = qMax(qRed(color), qMax(qGreen(color), qBlue(color)));
            const int low = qMin(qRed(color), qMin(qGreen(color), qBlue(color)));
            if (qAlpha(color) && high < 145 && high - low < 45)
                line[x] = qRgba(217, 228, 239, qAlpha(color));
        }
    }
    return image;
}

inline QPixmap readableIcon(const QPixmap &source)
{
    return QPixmap::fromImage(readableIconImage(source.toImage()));
}

inline bool isDarkNeutralPixel(QRgb color)
{
    const int high = qMax(qRed(color), qMax(qGreen(color), qBlue(color)));
    const int low = qMin(qRed(color), qMin(qGreen(color), qBlue(color)));
    return qAlpha(color) && high < 145 && high - low < 45;
}
