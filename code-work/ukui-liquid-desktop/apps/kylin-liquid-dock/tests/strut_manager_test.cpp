#include "PanelStrutMath.h"
#include <cstdio>
#include <cstdlib>

static int g_fails = 0;

static void expectEq(uint32_t actual, uint32_t expected, const char *label)
{
    if (actual == expected) {
        std::printf("PASS %s = %u\n", label, actual);
        return;
    }
    std::fprintf(stderr, "FAIL %s actual=%u expected=%u\n", label, actual, expected);
    ++g_fails;
}

static void expectArray(const StrutPartial &strut, const std::array<uint32_t, 12> &expected, const char *scene)
{
    std::printf("== %s ==\n", scene);
    for (int i = 0; i < 12; ++i) {
        char label[48];
        std::snprintf(label, sizeof(label), "%s[%d]", scene, i);
        expectEq(strut.values[static_cast<size_t>(i)], expected[static_cast<size_t>(i)], label);
    }
}

int main()
{
    // Single screen 1920x1080, 48px physical dock on the bottom.
    {
        const PhysRect screen{0, 0, 1920, 1080};
        const int root = virtualRootHeight({screen});
        expectEq(static_cast<uint32_t>(root), 1080, "single.virtualRootHeight");
        const auto strut = bottomEdgeStrut(root, screen, 48);
        expectArray(strut, {0, 0, 0, 48, 0, 0, 0, 0, 0, 0, 0, 1919}, "single");
    }

    // Dual equal-height 1920x1080 + 1920x1080, dock on the right screen.
    {
        const PhysRect left{0, 0, 1920, 1080};
        const PhysRect right{1920, 0, 1920, 1080};
        const int root = virtualRootHeight({left, right});
        expectEq(static_cast<uint32_t>(root), 1080, "dualEqual.virtualRootHeight");
        const auto strut = bottomEdgeStrut(root, right, 48);
        expectArray(strut, {0, 0, 0, 48, 0, 0, 0, 0, 0, 0, 1920, 3839}, "dualEqual-right");
        const auto leftStrut = bottomEdgeStrut(root, left, 48);
        expectArray(leftStrut, {0, 0, 0, 48, 0, 0, 0, 0, 0, 0, 0, 1919}, "dualEqual-left");
    }

    // Dual unequal height, top-aligned: 1920x1080 at y=0 and 1920x1200 at y=0.
    // Dock on the shorter screen sits 120px above the virtual root bottom.
    {
        const PhysRect shortScreen{0, 0, 1920, 1080};
        const PhysRect tallScreen{1920, 0, 1920, 1200};
        const int root = virtualRootHeight({shortScreen, tallScreen});
        expectEq(static_cast<uint32_t>(root), 1200, "dualOffset.virtualRootHeight");
        const auto shortStrut = bottomEdgeStrut(root, shortScreen, 48);
        expectArray(shortStrut, {0, 0, 0, 168, 0, 0, 0, 0, 0, 0, 0, 1919}, "dualOffset-short");
        const auto tallStrut = bottomEdgeStrut(root, tallScreen, 48);
        expectArray(tallStrut, {0, 0, 0, 48, 0, 0, 0, 0, 0, 0, 1920, 3839}, "dualOffset-tall");
    }

    // Golden baseline: 2880x1620 at DPR 1.5, 48 logical / 72 physical bottom dock.
    {
        const PhysRect screen{0, 0, 2880, 1620};
        const int root = virtualRootHeight({screen});
        expectEq(static_cast<uint32_t>(root), 1620, "baseline.virtualRootHeight");
        const auto strut = bottomEdgeStrut(root, screen, 72);
        expectArray(strut, {0, 0, 0, 72, 0, 0, 0, 0, 0, 0, 0, 2879}, "baseline-72");
    }

    if (g_fails != 0) {
        std::fprintf(stderr, "%d strut assertions failed\n", g_fails);
        return 1;
    }
    std::printf("ALL PASS PanelStrutManager multi-screen 12-tuple\n");
    return 0;
}
