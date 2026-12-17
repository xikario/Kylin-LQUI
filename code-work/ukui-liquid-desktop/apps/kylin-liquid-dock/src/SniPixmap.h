#pragma once
#include <QDBusArgument>
#include <QDBusMetaType>
#include <QDBusVariant>
#include <QIcon>
#include <QImage>
#include <QList>
#include <QMetaType>
#include <QPixmap>
#include <QtEndian>
#include <QVariant>
#include <algorithm>
#include <cstring>
#include <utility>

struct SniIconFrame {
    int width = 0;
    int height = 0;
    QByteArray pixels;
};

inline QDBusArgument &operator<<(QDBusArgument &argument, const SniIconFrame &icon)
{
    argument.beginStructure();
    argument << icon.width << icon.height << icon.pixels;
    argument.endStructure();
    return argument;
}

inline const QDBusArgument &operator>>(const QDBusArgument &argument, SniIconFrame &icon)
{
    argument.beginStructure();
    argument >> icon.width >> icon.height >> icon.pixels;
    argument.endStructure();
    return argument;
}

Q_DECLARE_METATYPE(SniIconFrame)
Q_DECLARE_METATYPE(QList<SniIconFrame>)

inline void sniRegisterDBusTypes()
{
    static bool registered = false;
    if (registered)
        return;
    qDBusRegisterMetaType<SniIconFrame>();
    qDBusRegisterMetaType<QList<SniIconFrame>>();
    registered = true;
}

inline QImage sniArgbImage(const SniIconFrame &frame)
{
    if (frame.width <= 0 || frame.height <= 0 || frame.width > 512 || frame.height > 512)
        return {};
    if (frame.pixels.size() < frame.width * frame.height * 4)
        return {};
    QImage image(frame.width, frame.height, QImage::Format_ARGB32);
    if (image.isNull())
        return {};
    const char *src = frame.pixels.constData();
    for (int y = 0; y < frame.height; ++y) {
        auto *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < frame.width; ++x) {
            quint32 packed = 0;
            std::memcpy(&packed, src + (y * frame.width + x) * 4, sizeof(packed));
            line[x] = static_cast<QRgb>(qFromBigEndian<quint32>(packed));
        }
    }
    return image;
}

inline int sniFrameSizeDistance(const SniIconFrame &frame, int target)
{
    return qAbs(qMax(frame.width, frame.height) - target);
}

inline QIcon sniIconFromFrames(const QVector<SniIconFrame> &frames)
{
    constexpr int kTargetPx = 32;
    QImage bestImage;
    int best = -1;
    for (int i = 0; i < frames.size(); ++i) {
        QImage image = sniArgbImage(frames[i]);
        if (image.isNull())
            continue;
        if (best < 0 || sniFrameSizeDistance(frames[i], kTargetPx) < sniFrameSizeDistance(frames[best], kTargetPx)) {
            best = i;
            bestImage = std::move(image);
        }
    }
    if (bestImage.isNull())
        return {};
    QIcon icon;
    icon.addPixmap(QPixmap::fromImage(bestImage));
    return icon;
}

inline QVector<SniIconFrame> sniFramesFromList(const QList<SniIconFrame> &list)
{
    QVector<SniIconFrame> frames;
    frames.reserve(list.size());
    for (const auto &frame : list)
        frames.append(frame);
    return frames;
}

inline SniIconFrame sniReadIconStructure(const QDBusArgument &arg)
{
    int width = 0;
    int height = 0;
    QByteArray bytes;
    arg.beginStructure();
    arg >> width >> height >> bytes;
    arg.endStructure();
    return {width, height, std::move(bytes)};
}

inline QVector<SniIconFrame> sniFramesFromArgument(const QDBusArgument &arg)
{
    QVector<SniIconFrame> frames;
    if (arg.currentType() == QDBusArgument::StructureType) {
        frames.append(sniReadIconStructure(arg));
        return frames;
    }
    arg.beginArray();
    while (!arg.atEnd()) {
        int w = 0, h = 0;
        QByteArray bytes;
        arg.beginStructure();
        arg >> w >> h >> bytes;
        arg.endStructure();
        frames.append({w, h, std::move(bytes)});
    }
    arg.endArray();
    return frames;
}

inline QVector<SniIconFrame> sniFramesFromVariantList(const QVariantList &list)
{
    QVector<SniIconFrame> frames;
    for (const QVariant &entry : list) {
        SniIconFrame frame;
        if (entry.userType() == qMetaTypeId<SniIconFrame>()) {
            frames.append(entry.value<SniIconFrame>());
            continue;
        }
        const QVariantList parts = entry.toList();
        if (parts.size() >= 3) {
            frame.width = parts[0].toInt();
            frame.height = parts[1].toInt();
            frame.pixels = parts[2].toByteArray();
            frames.append(frame);
        }
    }
    return frames;
}

inline QIcon sniPixmapFromDBus(QVariant value)
{
    sniRegisterDBusTypes();
    if (value.userType() == qMetaTypeId<QDBusVariant>())
        value = value.value<QDBusVariant>().variant();
    if (value.userType() == qMetaTypeId<QDBusArgument>()) {
        const QDBusArgument arg = value.value<QDBusArgument>();
        return sniIconFromFrames(sniFramesFromArgument(arg));
    }
    if (value.userType() == qMetaTypeId<QList<SniIconFrame>>())
        return sniIconFromFrames(sniFramesFromList(value.value<QList<SniIconFrame>>()));
    if (value.userType() == qMetaTypeId<SniIconFrame>())
        return sniIconFromFrames({value.value<SniIconFrame>()});
    if (value.userType() == QMetaType::QVariantList)
        return sniIconFromFrames(sniFramesFromVariantList(value.toList()));
    return {};
}

inline QString sniStringFromDBus(const QVariant &value)
{
    if (value.userType() == QMetaType::QString)
        return value.toString();
    if (value.canConvert<QString>())
        return value.toString();
    return {};
}
