#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

// Physical-pixel geometry used by _NET_WM_STRUT_PARTIAL. Logical QScreen
// rectangles must be multiplied by devicePixelRatio before they enter here.
struct PhysRect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    constexpr int right() const { return x + width; }
    constexpr int bottom() const { return y + height; }
};

struct StrutPartial {
    std::array<uint32_t, 12> values{};
    constexpr uint32_t left() const { return values[0]; }
    constexpr uint32_t right() const { return values[1]; }
    constexpr uint32_t top() const { return values[2]; }
    constexpr uint32_t bottom() const { return values[3]; }
    constexpr uint32_t bottomStartX() const { return values[10]; }
    constexpr uint32_t bottomEndX() const { return values[11]; }
};

inline int virtualRootHeight(const std::vector<PhysRect> &screens)
{
    int height = 0;
    for (const auto &screen : screens)
        height = std::max(height, screen.bottom());
    return height;
}

// Architect multi-monitor rule: a bottom dock on a shorter or vertically
// offset screen must reserve from the virtual root, not from that screen's
// local bottom. bottom_start_x / bottom_end_x are inclusive physical X.
inline StrutPartial bottomEdgeStrut(int rootPhysHeight, const PhysRect &screen, int physicalHeight)
{
    const int reserved = std::max(0, rootPhysHeight - screen.bottom()) + std::max(0, physicalHeight);
    const int startX = screen.x;
    const int endX = std::max(screen.x, screen.right() - 1);
    StrutPartial strut;
    strut.values = {
        0, 0, 0, static_cast<uint32_t>(std::max(0, reserved)),
        0, 0, 0, 0,
        0, 0,
        static_cast<uint32_t>(startX), static_cast<uint32_t>(endX)
    };
    return strut;
}
