// Narrow C ABI: background image preparation, cached one-shot Snell renders.
// No Qt objects cross Python's boundary and no continuous GPU loop is created.
#include "LiquidOpticsRenderer.h"
#include "LiquidMaterial.h"
#include "CohesiveGlass.h"
#include "WallpaperBackdrop.h"
#include "../ukui-fences/src/FenceMaterial.h"
#include <QApplication>
#include <QThread>
#include <QMetaObject>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <cmath>
#if defined(__GLIBC__)
#include <malloc.h>
#endif
struct MaterialContext {
    uint64_t id = 0;
    LiquidMaterial::Prepared material;
    QRect region;
    bool usedGpu = false;
    bool adaptiveSmoke = false;
};
struct MaterialSession;
static std::mutex g_sessionMutex;
static MaterialSession *g_session = nullptr;
// Keep one program/context warm for the process' 60-second reuse window.
// Closing releases the captured scene and all card textures; no render timer.
struct MaterialSession final : QObject {
    explicit MaterialSession(QObject *parent) : QObject(parent) { CohesiveGlass::configure(renderer); }
    ~MaterialSession() override {
        std::lock_guard<std::mutex> lock(g_sessionMutex);
        if (g_session == this) g_session = nullptr;
    }
    LiquidOpticsRenderer renderer;
    qreal dpr = 0;
    uint64_t activeContextId = 0;
};
static std::atomic<uint64_t> g_nextContextId{1};
static bool guiThread() { return qApp && QThread::currentThread() == qApp->thread(); }

static void clearSessionWallpaper(MaterialSession *target) {
    if (target) target->renderer.setWallpaper({});
}

extern "C" {
void *lqui_glass_create_region(const unsigned char *pixels, int width, int height, int stride, double dpr, int sx, int sy, int sw, int sh, int rx, int ry, int rw, int rh) {
    // QImage/QSettings preparation is safe in the background worker.
    if (!qApp || !pixels || width < 1 || height < 1 || width > 16384 || height > 16384 || stride < width * 4 || !std::isfinite(dpr) || dpr < .5 || dpr > 4) return nullptr;
    try {
        if (sw < 1 || sh < 1 || rw < 1 || rh < 1 || rw > 4096 || rh > 4096) return nullptr;
        auto context = std::make_unique<MaterialContext>();
        context->id = g_nextContextId.fetch_add(1, std::memory_order_relaxed);
        context->region = QRect(rx, ry, rw, rh);
        // A popup captures before mapping. Use the actual windows/wallpaper
        // behind it, rather than replacing that scene with the wallpaper file.
        QImage backdrop;
        if (QSize(width, height) == QSize(qRound(rw * dpr), qRound(rh * dpr))) {
            backdrop = QImage(pixels, width, height, stride, QImage::Format_ARGB32_Premultiplied).copy();
            backdrop.setDevicePixelRatio(dpr);
        } else {
            WallpaperBackdrop wallpaper;
            wallpaper.reload(QSize(1920, 1200));
            backdrop = wallpaper.sample(context->region, QRect(sx, sy, sw, sh), dpr);
        }
        if (backdrop.isNull()) return nullptr;
        context->material = LiquidMaterial::prepare(backdrop);
#if defined(__GLIBC__)
        malloc_trim(0); // return the decoder's temporary buffers, including worker arenas
#endif
        return context.release();
    } catch (...) { return nullptr; }
}
void *lqui_glass_create(const unsigned char *pixels, int width, int height, int stride, double dpr, int sx, int sy, int sw, int sh) {
    return lqui_glass_create_region(pixels, width, height, stride, dpr, sx, sy, sw, sh, sx, sy, sw, sh);
}
void lqui_glass_set_adaptive_smoke(void *handle, int enabled) {
    if (handle) static_cast<MaterialContext *>(handle)->adaptiveSmoke = enabled != 0;
}
static int renderMaterial(void *handle, int x, int y, int width, int height, double dpr, double radius, unsigned char *out, int outWidth, int outHeight, int stride, int fencePreset) {
    if (!guiThread() || !handle || !out || width < 1 || height < 1 || width > 4096 || height > 4096 || !std::isfinite(dpr) || !std::isfinite(radius) || dpr < .5 || dpr > 4 || outWidth < 1 || outHeight < 1 || stride < outWidth * 4) return 0;
    const QSize expected(qRound(width * dpr), qRound(height * dpr));
    if (expected != QSize(outWidth, outHeight)) return 0;
    try {
        auto *context = static_cast<MaterialContext *>(handle);
        const QRect rect(x, y, width, height);
        if (!context->region.contains(rect)) return 0;
        const uint64_t contextId = context->id;
        bool needRefresh = false;
        bool createdSession = false;
        MaterialSession *active = nullptr;
        {
            std::lock_guard<std::mutex> lock(g_sessionMutex);
            if (!g_session) {
                g_session = new MaterialSession(qApp);
                createdSession = true;
            }
            active = g_session;
            needRefresh = active->activeContextId != contextId || !qFuzzyCompare(active->dpr, dpr);
            if (needRefresh) {
                active->activeContextId = contextId;
                active->dpr = dpr;
            }
        }
        if (createdSession) {
            QObject::connect(qApp, &QCoreApplication::aboutToQuit, qApp, [] {
                MaterialSession *dying = nullptr;
                {
                    std::lock_guard<std::mutex> quitLock(g_sessionMutex);
                    if (g_session) {
                        g_session->activeContextId = 0;
                        dying = g_session;
                        g_session = nullptr;
                    }
                }
                delete dying;
            });
        }
        if (needRefresh) {
            if (context->material.source.devicePixelRatio() == dpr)
                active->renderer.setPreparedWallpaper(context->material);
            else {
                QImage scaled = context->material.source.scaled(
                    QSize(qRound(context->region.width() * dpr), qRound(context->region.height() * dpr)),
                    Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
                scaled.setDevicePixelRatio(dpr);
                active->renderer.setWallpaper(scaled);
            }
        }
        const QRect local = rect.translated(-context->region.topLeft());
        QImage image;
        if (fencePreset < 0) {
            CohesiveGlass::configure(active->renderer);
            image = CohesiveGlass::renderPopup(active->renderer, local, radius, context->adaptiveSmoke);
        } else {
            // Use the desktop's actual tone curves and optical pass, not a
            // tinted copy of a popup. Never touch the global desktop preset.
            FenceMaterial::configure(active->renderer, GlassFinish::scrimFromIndex(fencePreset),
                                     active->renderer.sampledBackdropTint(local));
            image = active->renderer.renderPanel(local, radius);
            const auto path = GlassFinish::squirclePath(QRectF(QPointF(), QSizeF(local.size())), radius);
            image = GlassFinish::withEdge(GlassFinish::withScrim(image,
                GlassFinish::scrimFromIndex(fencePreset)), path, false, radius);
        }
        context->usedGpu = active->renderer.usedGpu();
        if (image.isNull() || image.size() != expected) return 0;
        image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        for (int row = 0; row < image.height(); ++row) {
            std::memcpy(out + row * stride, image.constScanLine(row), outWidth * 4);
        }
        return 1;
    } catch (...) { return 0; }
}
int lqui_glass_render(void *handle, int x, int y, int width, int height, double dpr, double radius, unsigned char *out, int outWidth, int outHeight, int stride) {
    return renderMaterial(handle,x,y,width,height,dpr,radius,out,outWidth,outHeight,stride,-1);
}
int lqui_glass_render_fence(void *handle, int x, int y, int width, int height, double dpr, double radius, unsigned char *out, int outWidth, int outHeight, int stride, int preset) {
    if (preset < 0 || preset > 3) return 0;
    return renderMaterial(handle,x,y,width,height,dpr,radius,out,outWidth,outHeight,stride,preset);
}
int lqui_glass_used_gpu(void *handle) {
    auto *context = static_cast<MaterialContext *>(handle);
    return context && context->usedGpu;
}
void lqui_glass_destroy(void *handle) {
    if (!handle) return;
    auto *context = static_cast<MaterialContext *>(handle);
    const uint64_t dyingId = context->id;
    MaterialSession *sessionToClear = nullptr;
    const bool onGui = guiThread();
    {
        std::lock_guard<std::mutex> lock(g_sessionMutex);
        if (g_session && g_session->activeContextId == dyingId) {
            g_session->activeContextId = 0;
            if (onGui) {
                sessionToClear = g_session;
            } else {
                QMetaObject::invokeMethod(g_session, [target = g_session] {
                    bool shouldClear = false;
                    {
                        std::lock_guard<std::mutex> lock(g_sessionMutex);
                        shouldClear = g_session == target && g_session->activeContextId == 0;
                    }
                    if (shouldClear) clearSessionWallpaper(target);
                }, Qt::QueuedConnection);
            }
        }
    }
    if (sessionToClear) clearSessionWallpaper(sessionToClear);
    delete context;
#if defined(__GLIBC__)
    malloc_trim(0);
#endif
}
}
