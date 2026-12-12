// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  app/tools/character_export.h - A character type with its recovered skeleton as glTF (milestone V.3)
// =====================================================================================================
//  --export-character TYPE out.glb [--embed-textures]
//
//  Writes a glTF 2.0 binary for modellers: the type's mesh in its rest pose (the T / A pose of the
//  original's model, as the recovered skin has it), the skeleton (joints bone_00 ..., the hand sockets
//  hand_r / hand_l), the weights and every clip as an animation named after its character.ini state.
//  Coordinates as the game's model space: metres, Y up, the figure faces -Z. Textures are referenced by
//  name (out.glb next to <texture>.png) unless --embed-textures puts them into the file. Also writes
//  out_front.png and out_side.png: the rest pose drawn from the front and from the right (no window).
//
//  The file holds the original's art: it is for the player's own use and never part of Reborn.
// =====================================================================================================
#pragma once

#include "app/command_line.h"

namespace reborn {

/// Returns the process exit code.
int ExportCharacter(const AppOptions& options);

}  // namespace reborn
