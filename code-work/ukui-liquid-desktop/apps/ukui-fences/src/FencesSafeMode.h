#pragma once
#include <QByteArray>

inline bool fencesSafeMode()
{
    return qEnvironmentVariableIsSet("UKUI_FENCES_SAFE_MODE");
}

inline void applyFencesSafeModeEnvironment()
{
    if (!fencesSafeMode())
        return;
    qputenv("UKUI_LIQUID_GLASS_NO_GL", "1");
    qputenv("UKUI_FENCES_GLASS_NO_GL", "1");
}
