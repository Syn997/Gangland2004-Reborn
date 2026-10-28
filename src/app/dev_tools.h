// =====================================================================================================
//  app/dev_tools.h - Command line helpers for developers and modders (no window needed)
// =====================================================================================================
#pragma once

#include "app/command_line.h"

namespace reborn {

/// --dump-nav: loads the level of --scenario / --level and writes its walk grid as a BMP
/// (white = pavement, grey = road, black = blocked; 1 pixel = 1 metre, x to the right, z down).
/// Useful for choosing coordinates in scenario files. Returns the process exit code.
int DumpNavGrid(const AppOptions& options);

/// --list-buildings: prints every building of the level of --scenario / --level with its id (used by
/// scenarios to open a building), name, footprint centre, size and whether it has an interior.
int ListBuildings(const AppOptions& options);
/// --check-doors: the door layers of every building model with an interior (development aid).
int CheckDoors(const AppOptions& options);

}  // namespace reborn
