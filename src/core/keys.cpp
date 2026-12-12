// SPDX-License-Identifier: GPL-3.0-or-later
// core/keys.cpp - the rebindable keys (see keys.h)
#include "core/keys.h"

#include "core/ini_file.h"
#include "core/strings.h"

#include <array>

namespace reborn {

namespace {

constexpr int kCount = (int)KeyAction::Count;

// the original's key table (0x44e000) with its default keys; the scroll keys are Reborn's (the original
// turned the selected men with W A S D - Settings "W A S D with men selected")
const KeyActionInfo kInfo[kCount] = {
    {"ScrollUp", "Scroll up", KeyGroup::General, SDLK_w},
    {"ScrollDown", "Scroll down", KeyGroup::General, SDLK_s},
    {"ScrollLeft", "Scroll left", KeyGroup::General, SDLK_a},
    {"ScrollRight", "Scroll right", KeyGroup::General, SDLK_d},
    {"RotateClockwise", "Turn the view clockwise", KeyGroup::General, SDLK_v},
    {"RotateCounterClockwise", "Turn the view anticlockwise", KeyGroup::General, SDLK_b},
    {"BulletType", "Bullet type", KeyGroup::General, SDLK_x},
    {"Telephone", "Telephone", KeyGroup::General, SDLK_t},
    {"Details", "Boss details", KeyGroup::General, SDLK_g},
    {"Pause", "Pause", KeyGroup::General, SDLK_p},
    {"LastAction", "Go to the last event", KeyGroup::General, SDLK_BACKSPACE},   // the original's M (now the map's)
    {"House", "Go to the safehouse", KeyGroup::General, SDLK_h},
    {"HoldFire", "Hold fire", KeyGroup::General, SDLK_F5},
    {"CityMap", "City map", KeyGroup::General, SDLK_m},
    {"AlertHistory", "Alert history", KeyGroup::General, SDLK_l},   // T.8
    {"MoveWorld", "Drag the world (hold)", KeyGroup::General, SDLK_SPACE},
    {"RotateWorld", "Turn the world, all health bars (hold)", KeyGroup::General, SDLK_LALT},   // T.8: the bars
    {"ForceAttack", "Force attack (hold)", KeyGroup::General, SDLK_LCTRL},
    {"ToggleSelect", "Add to selection (hold)", KeyGroup::General, SDLK_LSHIFT},
    {"Roster", "Your men / your businesses", KeyGroup::General, SDLK_TAB},        // T.3 (Reborn's)
    {"IdleMan", "Next man without an order", KeyGroup::General, SDLK_PERIOD},
    {"SpeedUp", "Game faster", KeyGroup::General, SDLK_PLUS},                   // T.4 (Reborn's)
    {"SpeedDown", "Game slower", KeyGroup::General, SDLK_MINUS},
    {"Stamina", "Show stamina", KeyGroup::Character, SDLK_q},
    {"MedKit", "Medikit", KeyGroup::Character, SDLK_e},
    {"Reload", "Reload", KeyGroup::Character, SDLK_r},
    {"SitStand", "Crouch / stand", KeyGroup::Character, SDLK_c},
    {"Secondary", "Second weapon", KeyGroup::Character, SDLK_f},
    {"Stance", "Stance", KeyGroup::Character, SDLK_k},   // T.8
    {"VehicleView", "View turns with the car", KeyGroup::Vehicle, SDLK_e},
};

std::array<SDL_Keycode, kCount> gKeys = [] {
    std::array<SDL_Keycode, kCount> keys{};
    for (int i = 0; i < kCount; ++i) keys[i] = kInfo[i].defaultKey;
    return keys;
}();

// the right-hand twin of a left modifier; the keypad's twin of + - . (T.4)
SDL_Keycode Twin(SDL_Keycode key) {
    switch (key) {
    case SDLK_PLUS: return SDLK_KP_PLUS;
    case SDLK_MINUS: return SDLK_KP_MINUS;
    case SDLK_PERIOD: return SDLK_KP_PERIOD;
    case SDLK_KP_PLUS: return SDLK_PLUS;
    case SDLK_KP_MINUS: return SDLK_MINUS;
    case SDLK_KP_PERIOD: return SDLK_PERIOD;
    case SDLK_LCTRL: return SDLK_RCTRL;
    case SDLK_LSHIFT: return SDLK_RSHIFT;
    case SDLK_LALT: return SDLK_RALT;
    case SDLK_RCTRL: return SDLK_LCTRL;
    case SDLK_RSHIFT: return SDLK_LSHIFT;
    case SDLK_RALT: return SDLK_LALT;
    default: return SDLK_UNKNOWN;
    }
}

}  // namespace

const KeyActionInfo& KeyInfo(KeyAction action) { return kInfo[(int)action]; }
SDL_Keycode BoundKey(KeyAction action) { return gKeys[(int)action]; }
void BindKey(KeyAction action, SDL_Keycode key) { gKeys[(int)action] = key; }

void ResetKeys() {
    for (int i = 0; i < kCount; ++i) gKeys[i] = kInfo[i].defaultKey;
}

bool KeyIs(KeyAction action, SDL_Keycode pressed) {
    const SDL_Keycode key = BoundKey(action);
    if (key == SDLK_UNKNOWN || pressed == SDLK_UNKNOWN) return false;
    if (pressed >= 'A' && pressed <= 'Z') pressed += 'a' - 'A';
    return pressed == key || (Twin(key) != SDLK_UNKNOWN && pressed == Twin(key));
}

namespace {
std::array<Uint8, SDL_NUM_SCANCODES> gTestHeld{};   // --hold
std::array<Uint8, SDL_NUM_SCANCODES> gMerged{};
bool gAnyTestHeld = false;
}  // namespace

const Uint8* KeyboardState() {
    int count = 0;
    const Uint8* state = SDL_GetKeyboardState(&count);
    if (!gAnyTestHeld) return state;
    for (int i = 0; i < SDL_NUM_SCANCODES; ++i) gMerged[(size_t)i] = (Uint8)((i < count && state[i]) || gTestHeld[(size_t)i]);
    return gMerged.data();
}

void SetTestKeyHeld(SDL_Scancode key, bool held) {
    if (key <= SDL_SCANCODE_UNKNOWN || key >= SDL_NUM_SCANCODES) return;
    gTestHeld[(size_t)key] = held ? 1 : 0;
    gAnyTestHeld = false;
    for (Uint8 k : gTestHeld) gAnyTestHeld = gAnyTestHeld || k;
}

bool KeyHeld(KeyAction action) {
    const SDL_Keycode key = BoundKey(action);
    if (key == SDLK_UNKNOWN) return false;
    const Uint8* state = KeyboardState();
    if (state[SDL_GetScancodeFromKey(key)]) return true;
    const SDL_Keycode twin = Twin(key);
    return twin != SDLK_UNKNOWN && state[SDL_GetScancodeFromKey(twin)];
}

std::string KeyName(SDL_Keycode key) {
    if (key == SDLK_UNKNOWN) return "None";
    const char* name = SDL_GetKeyName(key);
    return name && *name ? name : "None";
}

bool KeyClashes(KeyAction action) {
    const SDL_Keycode key = BoundKey(action);
    if (key == SDLK_UNKNOWN) return false;
    const KeyGroup group = KeyInfo(action).group;
    for (int i = 0; i < kCount; ++i) {
        if (i == (int)action || !KeyIs((KeyAction)i, key)) continue;
        const KeyGroup other = kInfo[i].group;
        if (other == group || other == KeyGroup::General || group == KeyGroup::General) return true;
    }
    return false;
}

void LoadKeys(const IniFile& ini) {
    ResetKeys();
    for (int i = 0; i < kCount; ++i) {
        const std::string name = Trim(ini.Get("keys", ToLower(kInfo[i].id), ""));
        if (name.empty()) continue;
        if (ToLower(name) == "none") gKeys[i] = SDLK_UNKNOWN;
        else if (SDL_Keycode key = SDL_GetKeyFromName(name.c_str()); key != SDLK_UNKNOWN) gKeys[i] = key;
    }
    // settings saved before the city map (T.1) have the last event on M: it moves to its new default
    if (ini.Get("keys", "citymap", "").empty() && gKeys[(int)KeyAction::LastAction] == SDLK_m)
        gKeys[(int)KeyAction::LastAction] = kInfo[(int)KeyAction::LastAction].defaultKey;
}

void SaveKeys(std::ostream& out) {
    out << "[Keys]\n";
    for (int i = 0; i < kCount; ++i) out << kInfo[i].id << " = " << KeyName(gKeys[i]) << "\n";
}

}  // namespace reborn
