// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/campaign/sandbox.h - The SANDBOX's rules (milestone U, Reborn's own: free play beyond the Skirmish)
// =====================================================================================================
//  A sandbox game is a skirmish (game/campaign/scenario.h MakeSkirmishScenario) on a whole district or on the
//  joined city (game/city/city_join.h), with rules the player sets on the FREE MODE screen. They travel in the
//  scenario's [Sandbox] section, one key per option, and are kept in a saved game:
//
//      [Sandbox]                 start resources
//      Start       = arrival     arrival (a capo under a boss) | boss (your own safehouse, two guards) | takedown
//                                (at war with the boss from the start, with the men to kill him)
//      Money       = 15000       your start money in $
//      Men         = 0           men who stand with your capo at the start ...
//      MenType     = GUNMAN      ... of this character type
//      Bullets     = 100         % of the map's start ammunition
//      Medikits    = 100         % of the map's start medikits
//      Businesses  = 0           businesses next to your safehouse that are yours from the start
//      Car         = none        a car at your safehouse (a vehicle type)
//                                the world
//      Police      = normal      off | normal | strong (two patrols a station)
//      Chief       = 1           the Chief of Police and his visits
//      People      = 100         % of the map's people in the streets
//      Hour        = -1          the hour the game starts at (-1: the map's)
//      Clock       = 100         % of the original's clock (0: the time stands still)
//      Weather     = settings    settings | clear | rain | snow | fog | changing
//      FogOfWar    = default     default | off (the whole city in view) | all (also every rival on the maps)
//                                rivals and economy
//      RivalMoney  = 2000        the computer families' start money
//      RivalMen    = 100         % of the map's recruit limit of a computer family
//      RivalsAllied = 0          the computer families do not fight each other
//      Income      = 100         % of every business's income
//      MenPrice    = 100         % of the price to hire a man
//      WeaponPrice = 100         % of the weapon prices
//                                goals: every goal that is set must be reached; none set = no winner
//      GoalFamilies   = 1        wipe out every other family
//      GoalBusinesses = 0        own this many businesses
//      GoalDistrict   = 0        own every business of one district
//      GoalCity       = 0        own every business of the map
//      GoalMoney      = 0        have this much money
//      GoalDays       = 0        be alive after this many game days
//      TimeLimit      = 0        minutes to reach the goals in (0: no limit)
//
//  SandboxOptions() describes every option (range, default, texts) for the screen; SandboxRules holds the values.
// =====================================================================================================
#pragma once

#include "core/ini_file.h"

#include <map>
#include <string>
#include <vector>

namespace reborn {

struct SandboxOption {
    enum class Kind { Slider, Choice, Toggle };
    enum class Group { Start, World, Rivals, Goals };

    std::string key;      // the key in [Sandbox], lower case
    std::string label, help;
    Group group = Group::Start;
    Kind kind = Kind::Slider;
    // sliders
    int min = 0, max = 1, step = 1, fallback = 0;
    std::string prefix, suffix;   // "$", " %", " min"
    std::string minText;          // shown instead of the number at `min` ("Off", "As the map")
    // choices: the values stored and what the screen shows for them (same order; `fallbackChoice` is the default)
    std::vector<std::string> choices, choiceNames;
    std::string fallbackChoice;
};

/// Every option, in the screen's order. `menTypes` / `cars` are the character and vehicle types of the install
/// that the two type choices offer (the caller knows them; empty: the defaults only).
std::vector<SandboxOption> SandboxOptions(const std::vector<std::pair<std::string, std::string>>& menTypes = {},
                                          const std::vector<std::string>& cars = {});
const char* SandboxGroupName(SandboxOption::Group group);

class SandboxRules {
public:
    /// The defaults: a game like the Skirmish's.
    SandboxRules();
    /// The scenario's [Sandbox] section (missing keys: the defaults); `present` when the scenario has one.
    static SandboxRules FromIni(const IniFile& ini, bool* present = nullptr);
    /// "key=value;key=value" (saved games, the profile's preset) and back.
    std::string Serialize() const;
    static SandboxRules Parse(const std::string& text);
    /// "[Sandbox]\nKey = value\n..." for the scenario.
    std::string IniText() const;

    int Int(const std::string& key) const;
    bool On(const std::string& key) const { return Int(key) != 0; }
    std::string Text(const std::string& key) const;
    void Set(const std::string& key, const std::string& value);
    void Set(const std::string& key, int value) { Set(key, std::to_string(value)); }
    bool operator==(const SandboxRules& other) const { return mValues == other.mValues; }
    bool operator!=(const SandboxRules& other) const { return !(*this == other); }

    /// A goal is set (else nobody wins).
    bool HasGoal() const;

private:
    std::map<std::string, std::string> mValues;
};

/// The built-in presets of the screen ("Standard" first).
struct SandboxPreset {
    std::string name, help;
    SandboxRules rules;
};
const std::vector<SandboxPreset>& SandboxPresets();

/// The value of an option as the screen shows it ("$15000", "Off", "Strong").
std::string SandboxValueText(const SandboxOption& option, const SandboxRules& rules);

}  // namespace reborn
