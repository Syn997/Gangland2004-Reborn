// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  core/keys.h - The keys of the game, rebindable (milestone Q.10: the original's KEY CONFIG screen)
// =====================================================================================================
//  The original builds its key table at gangland.exe 0x44e000 (DirectInput scancodes, groups general,
//  character, vehicle and fixed). Reborn keeps the same actions with the same default keys; the player
//  changes them on the CONTROLS screen and they are kept in Reborn/settings.ini:
//
//      [Keys]
//      MedKit = E                       SDL key names (SDL_GetKeyName), "None" = unbound
//
//  Not rebindable: the selection groups 0 - 9 (Ctrl + number defines one), the function bar keys F1 - F4
//  (they do what the bar's buttons do), the arrow keys (always scroll), Esc, F6 / F9 (quick save / load),
//  F11 and F12. The keys of one group must differ, a group's key may also be a general key's (the
//  original's E: medikit for a man, "the view turns with the car" for a car) - the screen marks clashes.
// =====================================================================================================
#pragma once

#include <SDL.h>

#include <ostream>
#include <string>

namespace reborn {

class IniFile;

enum class KeyAction {
    // general
    ScrollUp, ScrollDown, ScrollLeft, ScrollRight,
    RotateClockwise, RotateCounterClockwise,
    BulletType, Telephone, Details, Pause, LastAction, House, HoldFire,
    CityMap,       // T.1: the map of the whole city (M; the original's M, LastAction, moved to Backspace)
    AlertHistory,  // T.8: the list of the last alerts (L)
    MoveWorld,     // held: the mouse drags the world; a tap centres the view on the selection
    RotateWorld,   // held: the mouse turns the view; T.8: and every health bar shows
    ForceAttack,   // held: a right click attacks whatever is under it (also a bomb thrown at the ground)
    ToggleSelect,  // held: a left click adds a man to the selection or takes him out
    Roster,        // T.3: the list of your men, again: your businesses (Tab)
    IdleMan,       // T.3: the next man without an order (period)
    SpeedUp,       // T.4: game speed 1x / 2x / 3x (+ and -; the keypad's too)
    SpeedDown,
    // character
    Stamina, MedKit, Reload, SitStand, Secondary,
    Stance,        // T.8: the selected men's stance: normal / aggressive / defensive (K)
    // vehicle
    VehicleView,
    Count
};

enum class KeyGroup { General, Character, Vehicle };

struct KeyActionInfo {
    const char* id;     // the name in settings.ini
    const char* name;   // shown on the CONTROLS screen (translated with Tr)
    KeyGroup group;
    SDL_Keycode defaultKey;
};

const KeyActionInfo& KeyInfo(KeyAction action);
SDL_Keycode BoundKey(KeyAction action);
void BindKey(KeyAction action, SDL_Keycode key);
void ResetKeys();

/// True when `pressed` is the action's key (a left modifier key also matches the right one, + - . the keypad's).
bool KeyIs(KeyAction action, SDL_Keycode pressed);
/// True while the action's key is held down.
bool KeyHeld(KeyAction action);
/// SDL's keyboard state, with the keys an automated test holds (--hold) added: read this instead of
/// SDL_GetKeyboardState wherever a held key matters.
const Uint8* KeyboardState();
/// Automated tests (--hold S:KEY:seconds): the key counts as held until released.
void SetTestKeyHeld(SDL_Scancode key, bool held);
/// "E", "Left Ctrl", "Space", "None".
std::string KeyName(SDL_Keycode key);
/// Another action of the same group (or a general one) already has `action`'s key.
bool KeyClashes(KeyAction action);

void LoadKeys(const IniFile& ini);   // [Keys]
void SaveKeys(std::ostream& out);

}  // namespace reborn
