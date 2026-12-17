#pragma once
#include <QByteArray>
#include <QFile>
#include <QImage>
#include <QRgb>
#include <algorithm>
#include <cstdint>
#include <cstring>

inline quint16 icoU16(const QByteArray &bytes, int offset)
{
    if (offset < 0 || offset + 1 >= bytes.size())
        return 0;
    return static_cast<quint16>(static_cast<uchar>(bytes[offset])
                                | (static_cast<quint16>(static_cast<uchar>(bytes[offset + 1])) << 8));
}

inline quint32 icoU32(const QByteArray &bytes, int offset)
{
    if (offset < 0 || offset + 3 >= bytes.size())
        return 0;
    return static_cast<quint32>(static_cast<uchar>(bytes[offset])
                                | (static_cast<quint32>(static_cast<uchar>(bytes[offset + 1])) << 8)
                                | (static_cast<quint32>(static_cast<uchar>(bytes[offset + 2])) << 16)
                                | (static_cast<quint32>(static_cast<uchar>(bytes[offset + 3])) << 24));
}

inline qint32 icoI32(const QByteArray &bytes, int offset)
{
    return static_cast<qint32>(icoU32(bytes, offset));
}

inline bool icoIsPng(const QByteArray &bytes)
{
    static const char kPng[] = {'\x89', 'P', 'N', 'G', '\r', '\n', '\x1a', '\n'};
    return bytes.size() >= 8 && std::memcmp(bytes.constData(), kPng, 8) == 0;
}

inline QImage icoDecodeDib(const QByteArray &dib)
{
    if (dib.size() < 40)
        return {};
    const qint32 header = icoI32(dib, 0);
    if (header < 40)
        return {};
    const int width = icoI32(dib, 4);
    const qint32 rawHeight = icoI32(dib, 8);
    const int height = rawHeight < 0 ? -rawHeight : rawHeight;
    const int visualHeight = (rawHeight > 0 && height % 2 == 0 && height / 2 == width) ? height / 2 : (rawHeight < 0 ? height : (height > width * 2 ? height / 2 : height));
    const int bitCount = icoU16(dib, 14);
    const quint32 compression = icoU32(dib, 16);
    if (width <= 0 || visualHeight <= 0 || width > 512 || visualHeight > 512 || compression != 0)
        return {};
    const int paletteEntries = (bitCount <= 8) ? (icoU32(dib, 32) ? static_cast<int>(icoU32(dib, 32)) : (1 << bitCount)) : 0;
    const int pixelOffset = header + paletteEntries * 4;
    if (pixelOffset < 40 || pixelOffset > dib.size())
        return {};
    QImage image(width, visualHeight, QImage::Format_ARGB32);
    if (image.isNull())
        return {};
    image.fill(Qt::transparent);
    const bool bottomUp = rawHeight > 0;
    if (bitCount == 32) {
        const int stride = width * 4;
        for (int y = 0; y < visualHeight; ++y) {
            const int srcY = bottomUp ? (visualHeight - 1 - y) : y;
            const int row = pixelOffset + srcY * stride;
            if (row + stride > dib.size())
                break;
            auto *line = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = 0; x < width; ++x) {
                const int i = row + x * 4;
                line[x] = qRgba(static_cast<uchar>(dib[i + 2]),
                                static_cast<uchar>(dib[i + 1]),
                                static_cast<uchar>(dib[i + 0]),
                                static_cast<uchar>(dib[i + 3]));
            }
        }
        return image;
    }
    if (bitCount == 24) {
        const int stride = (width * 3 + 3) & ~3;
        for (int y = 0; y < visualHeight; ++y) {
            const int srcY = bottomUp ? (visualHeight - 1 - y) : y;
            const int row = pixelOffset + srcY * stride;
            if (row + width * 3 > dib.size())
                break;
            auto *line = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = 0; x < width; ++x) {
                const int i = row + x * 3;
                line[x] = qRgba(static_cast<uchar>(dib[i + 2]),
                                static_cast<uchar>(dib[i + 1]),
                                static_cast<uchar>(dib[i + 0]),
                                255);
            }
        }
        return image;
    }
    return {};
}

inline QImage icoBestImage(const QByteArray &bytes)
{
    if (bytes.size() < 6)
        return {};
    if (icoU16(bytes, 0) != 0 || icoU16(bytes, 2) != 1)
        return QImage::fromData(bytes);
    const int count = icoU16(bytes, 4);
    if (count <= 0 || count > 64)
        return {};
    QImage best;
    int bestArea = 0;
    for (int i = 0; i < count; ++i) {
        const int entry = 6 + i * 16;
        if (entry + 16 > bytes.size())
            break;
        const quint32 size = icoU32(bytes, entry + 8);
        const quint32 offset = icoU32(bytes, entry + 12);
        if (offset >= static_cast<quint32>(bytes.size()) || size == 0)
            continue;
        const int take = std::min(static_cast<int>(size), bytes.size() - static_cast<int>(offset));
        const QByteArray payload = bytes.mid(static_cast<int>(offset), take);
        QImage image = icoIsPng(payload) ? QImage::fromData(payload, "PNG") : icoDecodeDib(payload);
        if (image.isNull())
            continue;
        const int area = image.width() * image.height();
        if (area > bestArea) {
            best = image;
            bestArea = area;
        }
    }
    return best;
}

inline QImage loadIcoFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 8 * 1024 * 1024)
        return {};
    return icoBestImage(file.readAll());
}
