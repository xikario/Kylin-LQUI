#pragma once
#include <QRect>
#include <QtGlobal>
#include <algorithm>

struct DockPlacement {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 48;
};

inline int dockWidthForContent(int screenWidth, int contentWidth, int centeredPercent = 61, int maxPercent = 94)
{
    const int preferred = std::max(1, screenWidth * centeredPercent / 100);
    const int cap = std::max(preferred, screenWidth * maxPercent / 100);
    return std::min(cap, std::max(preferred, contentWidth));
}

inline DockPlacement placeBottomDock(const QRect &screen, int contentWidth, int logicalHeight = 48,
                                     int centeredPercent = 61, int maxPercent = 94, bool centered = true)
{
    DockPlacement place;
    place.height = std::max(1, logicalHeight);
    place.width = centered ? dockWidthForContent(screen.width(), contentWidth, centeredPercent, maxPercent)
                           : screen.width();
    place.x = screen.x() + (screen.width() - place.width) / 2;
    place.y = screen.bottom() + 1 - place.height;
    return place;
}

inline int physicalStrutHeight(int logicalHeight, qreal devicePixelRatio)
{
    return qRound(std::max(1, logicalHeight) * devicePixelRatio);
}
