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
# In-place fade: per-frame X11 moves/reshapes stall the compositor on the FTG340.
OPEN_MS, CLOSE_MS = 150, 120
EDGE_WIDTH = 1.0
TEXT, MUTED, ACCENT = '#eef3fa', '#b9c9d8', '#a0e7ce'


def edge_color():
    return G.QColor(255, 255, 255, 92)


def fallback_fill():
    return G.QColor(23, 33, 44, 242)


def shape(rect, radius=RADIUS):
    rect = C.QRectF(rect)
    path = G.QPainterPath()
    if rect.isEmpty():
        return path
    s = max(0., min(radius*1.45, rect.width()/2, rect.height()/2))
    if not s:
        path.addRect(rect)
        return path
    centres = ((rect.right()-s, rect.top()+s), (rect.right()-s, rect.bottom()-s),
               (rect.left()+s, rect.bottom()-s), (rect.left()+s, rect.top()+s))
    for corner, (cx, cy) in enumerate(centres):
        for i in range(17):
            step = i if corner % 2 else 16-i
            angle = math.pi*step/32
            x = 0. if step == 16 else math.cos(angle)**(2/3)
            y = math.sin(angle)**(2/3)
            point = C.QPointF(cx + (s if corner < 2 else -s)*x, cy + (-s if corner in (0, 3) else s)*y)
            if corner == 0 and i == 0:
                path.moveTo(point)
            else:
                path.lineTo(point)
    path.closeSubpath()
    return path


@lru_cache(maxsize=4)
def _layer(width, height, radius, dpr, flat):
    image = G.QImage(math.ceil(width*dpr), math.ceil(height*dpr), G.QImage.Format_ARGB32_Premultiplied)
    image.setDevicePixelRatio(dpr)
    image.fill(C.Qt.transparent)
    rect = C.QRectF(0, 0, width, height)
    painter = G.QPainter(image)
    painter.setRenderHint(G.QPainter.Antialiasing)
    if flat:
        painter.fillPath(shape(rect, radius), fallback_fill())
    rim = G.QLinearGradient(rect.topLeft(), rect.bottomRight())
    rim.setColorAt(0., edge_color())
    rim.setColorAt(.45, G.QColor(232, 244, 255, 28))
    rim.setColorAt(1., G.QColor(220, 238, 255, 54))
    painter.setBrush(C.Qt.NoBrush)
    painter.setPen(G.QPen(G.QBrush(rim), EDGE_WIDTH, C.Qt.SolidLine, C.Qt.FlatCap, C.Qt.RoundJoin))
    inset = EDGE_WIDTH / 2
    painter.drawPath(shape(rect.adjusted(inset, inset, -inset, -inset), radius-inset))
    painter.end()
    return image


def _paint_layer(painter, rect, radius, flat):
    device = painter.device()
    key = (rect.width(), rect.height(), radius, device.devicePixelRatioF(), flat)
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


def paint_edge(painter, rect, radius=RADIUS):
    rect = C.QRectF(rect)
    if not rect.isEmpty():
        painter.save()
        painter.setCompositionMode(G.QPainter.CompositionMode_SourceOver)
        _paint_layer(painter, rect, radius, False)
        painter.restore()


def paint_fallback(painter, rect, radius=RADIUS):
    rect = C.QRectF(rect)
    if not rect.isEmpty():
        _paint_layer(painter, rect, radius, True)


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
