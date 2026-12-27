#pragma once
#include "Settings.h"

namespace FolderCli {
inline const QString prefix = QStringLiteral("LQUI_FOLDER_CLI=1 exec ");
enum class Link { Absent, Custom, Linked, Locked, InvalidCommand, Error };
Link sync(const Settings &selection);
int runAcp(int argc, char **argv);
}
