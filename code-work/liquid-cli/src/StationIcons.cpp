#include "StationIcons.h"

#include <QApplication>
#include <QIconEngine>
#include <QImageReader>
#include <QPainter>
#include <QStyle>
#include <QStyleOption>
#include <utility>

namespace {
// Keep the last control-sized raster with the icon that
// uses it. QSvgIconEngine and QPixmapIconEngine otherwise populate a second
// process-wide cache whose eviction timer continues after the drawer hides.
class StationIconEngine final : public QIconEngine {
public:
    StationIconEngine(const QString &name, const QColor &ink)
        : path(QStringLiteral(":/icons/") + name + QStringLiteral(".svg")), ink(ink) {}

    explicit StationIconEngine(const QImage &source) : source(source) {}

    QIconEngine *clone() const override { return new StationIconEngine(*this); }

    QSize actualSize(const QSize &box, QIcon::Mode, QIcon::State) override {
        if (!source.isNull())
            return source.size().scaled(box.boundedTo(source.size()), Qt::KeepAspectRatio);
        const int side = qMin(box.width(), box.height());
        return QSize(side, side);
    }

    QPixmap pixmap(const QSize &box, QIcon::Mode mode, QIcon::State state) override {
        return render(actualSize(box, mode, state), mode, 1.0);
    }

    void paint(QPainter *p, const QRect &rect, QIcon::Mode mode, QIcon::State state) override {
        const qreal scale = p->device()->devicePixelRatioF();
        const QSize size = actualSize(rect.size(), mode, state);
        const QPixmap icon = render(size * scale, mode, scale);
        p->drawPixmap(rect, icon, icon.rect());
    }

protected:
    void virtual_hook(int id, void *data) override {
        if (id == ScaledPixmapHook) {
            auto *arg = static_cast<ScaledPixmapArgument *>(data);
            arg->pixmap = render(actualSize(arg->size, arg->mode, arg->state), arg->mode, arg->scale);
        } else {
            QIconEngine::virtual_hook(id, data);
        }
    }

private:
    QPixmap render(const QSize &pixels, QIcon::Mode mode, qreal scale) {
        if (pixels.isEmpty()) return {};
        QPixmap normal = last;
        if (normal.size() != pixels || normal.devicePixelRatio() != scale) {
            QImage image;
            if (source.isNull()) {
                QImageReader reader(path);
                reader.setScaledSize(pixels);
                image = reader.read();
            } else {
                image = source.scaled(pixels, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            }
            if (image.isNull()) return {};
            if (ink.isValid()) {
                image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
                QPainter painter(&image);
                painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
                painter.fillRect(image.rect(), ink);
            }
            image.setDevicePixelRatio(scale);
            normal = QPixmap::fromImage(std::move(image));
            // Large window-manager icon sizes are typically requested only once.
            if (pixels.width() <= 128) last = normal;
        }
        if (mode == QIcon::Normal) return normal;
        QStyleOption option;
        option.palette = QApplication::palette();
        return QApplication::style()->generatedIconPixmap(mode, normal, &option);
    }

    QString path;
    QColor ink;
    QImage source;
    QPixmap last;
};
}

QIcon stationIcon(const QString &name, const QColor &ink) {
    return QIcon(new StationIconEngine(name, ink));
}

QIcon stationIcon(const QImage &source) {
    return source.isNull() ? QIcon{} : QIcon(new StationIconEngine(source));
}
