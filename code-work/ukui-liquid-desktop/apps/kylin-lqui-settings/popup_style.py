"""One look for every taskbar popup (Python twin of
shared/liquid-popup/src/PopupStyle.h; keep the two in sync).

Start menu, quick settings, calendar and AI station share the shape, edge,
flat fallback, text colours and the in-place fade. There are no per-popup
skins; the global effects tier decides glass vs. fallback and motion scale.
"""
from functools import lru_cache
import math

from PyQt5 import QtCore as C, QtGui as G

RADIUS = 24
GAP = 8
# Keep in lockstep with GlassCorners::kCornerCubicSegments.
CORNER_CUBIC_SEGMENTS = 6
CORNER_EXPONENT = 3.0
# In-place fade: per-frame X11 moves/reshapes stall the compositor on the FTG340.
OPEN_MS, CLOSE_MS = 150, 120
EDGE_WIDTH = 1.0
TEXT, MUTED, ACCENT = '#eef3fa', '#b9c9d8', '#a0e7ce'


def corner_span(width, height, radius, exponent=CORNER_EXPONENT):
    scale = 1.0 + 0.45 * max(0.0, min(exponent - 2.0, 1.0))
    return max(0.0, min(radius * scale, width / 2.0, height / 2.0))


# Unit n=3 half corner; see GlassCorners::g2Control for the constraints.
G2_HALF = (
    (1.0, 0.0), (1.0, 0.0834061792379699), (1.0, 0.1671037362877691),
    (0.9947643019740979, 0.25), (0.9888439963651067, 0.34373558455663306),
    (0.9760479491894581, 0.43931729855183455), (0.9476852231045627, 0.53),
    (0.9191131733009854, 0.6213519615267077), (0.87250243379381, 0.7148986181743895),
    (0.7937005259840998, 0.7937005259840998),
)
G2_CORNER = G2_HALF + tuple((y, x) for x, y in reversed(G2_HALF[:-1]))


def edge_color():
    return G.QColor(255, 255, 255, 92)


def fallback_fill():
    return G.QColor(23, 33, 44, 242)


def shape(rect, radius=RADIUS):
    rect = C.QRectF(rect)
    path = G.QPainterPath()
    if rect.isEmpty():
        return path
    s = corner_span(rect.width(), rect.height(), radius)
    if not s:
        path.addRect(rect)
        return path
    centres = ((rect.right()-s, rect.top()+s), (rect.right()-s, rect.bottom()-s),
               (rect.left()+s, rect.bottom()-s), (rect.left()+s, rect.top()+s))
    signs = ((s, -s), (s, s), (-s, s), (-s, -s))
    reverse = (True, False, True, False)
    for corner, ((cx, cy), (sx, sy), flipped) in enumerate(zip(centres, signs, reverse)):
        data = reversed(G2_CORNER) if flipped else G2_CORNER
        points = [C.QPointF(cx + sx*x, cy + sy*y) for x, y in data]
        if corner == 0:
            path.moveTo(points[0])
        else:
            path.lineTo(points[0])
        for i in range(1, len(points), 3):
            path.cubicTo(points[i], points[i+1], points[i+2])
    path.closeSubpath()
    return path


@lru_cache(maxsize=8)
def _layer(width, height, radius, dpr, flat, light=False):
    image = G.QImage(math.ceil(width*dpr), math.ceil(height*dpr), G.QImage.Format_ARGB32_Premultiplied)
    image.setDevicePixelRatio(dpr)
    image.fill(C.Qt.transparent)
    rect = C.QRectF(0, 0, width, height)
    painter = G.QPainter(image)
    painter.setRenderHint(G.QPainter.Antialiasing)
    if flat:
        painter.fillPath(shape(rect, radius), G.QColor(242, 247, 252, 238) if light else fallback_fill())
    painter.setBrush(C.Qt.NoBrush)
    if light:
        painter.setPen(G.QPen(G.QColor(18, 32, 48, 38), EDGE_WIDTH, C.Qt.SolidLine, C.Qt.FlatCap, C.Qt.RoundJoin))
        painter.drawPath(shape(rect, radius))
        highlight = G.QLinearGradient(rect.topLeft(), C.QPointF(rect.left(), rect.top() + min(28.0, rect.height() * .35)))
        highlight.setColorAt(0., G.QColor(255, 255, 255, 175))
        highlight.setColorAt(1., G.QColor(255, 255, 255, 36))
        inset = EDGE_WIDTH / 2
        painter.setPen(G.QPen(G.QBrush(highlight), EDGE_WIDTH, C.Qt.SolidLine, C.Qt.FlatCap, C.Qt.RoundJoin))
        painter.drawPath(shape(rect.adjusted(inset, inset, -inset, -inset), radius-inset))
    else:
        rim = G.QLinearGradient(rect.topLeft(), rect.bottomRight())
        rim.setColorAt(0., edge_color())
        rim.setColorAt(.45, G.QColor(232, 244, 255, 28))
        rim.setColorAt(1., G.QColor(220, 238, 255, 54))
        painter.setPen(G.QPen(G.QBrush(rim), EDGE_WIDTH, C.Qt.SolidLine, C.Qt.FlatCap, C.Qt.RoundJoin))
        inset = EDGE_WIDTH / 2
        painter.drawPath(shape(rect.adjusted(inset, inset, -inset, -inset), radius-inset))
    painter.end()
    return image


def _paint_layer(painter, rect, radius, flat, light=False):
    device = painter.device()
    key = (rect.width(), rect.height(), radius, device.devicePixelRatioF(), flat, bool(light))
    # Each visible card retains its own surface even when neighbouring cards
    # have many different sizes. Temporary image painters use the small LRU.
    if isinstance(device, C.QObject):
        cached = getattr(device, '_popup_style_layer', None)
        if cached is None or cached[0] != key:
            cached = device._popup_style_layer = (key, _layer(*key))
        image = cached[1]
    else:
        image = _layer(*key)
    painter.drawImage(rect.topLeft(), image)


def paint_edge(painter, rect, radius=RADIUS, light=False):
    rect = C.QRectF(rect)
    if not rect.isEmpty():
        painter.save()
        painter.setCompositionMode(G.QPainter.CompositionMode_SourceOver)
        _paint_layer(painter, rect, radius, False, light)
        painter.restore()


def paint_fallback(painter, rect, radius=RADIUS, light=False):
    rect = C.QRectF(rect)
    if not rect.isEmpty():
        _paint_layer(painter, rect, radius, True, light)


def apply_paint_transform(painter, rect, edge, progress):
    if not 0.0 < progress < .999:
        return
    import effects_policy
    if effects_policy.level() != 'full' or effects_policy.reduced_motion():
        return
    eased = 1.0 - (1.0 - progress) ** 3
    scale = .978 + .022 * eased
    dy = (1.0 - eased) * (-4.0 if edge == 2 else 4.0)
    center = C.QRectF(rect).center()
    painter.translate(center.x(), center.y() + dy)
    painter.scale(scale, scale)
    painter.translate(-center)
    painter.setRenderHint(G.QPainter.SmoothPixmapTransform)


def fade_duration(opening, remaining=1.0):
    """Milliseconds for the open/close fade, scaled by the global effects policy."""
    import effects_policy
    full = OPEN_MS if opening else CLOSE_MS
    return max(0, round(full * effects_policy.motion_scale() * abs(remaining)))
