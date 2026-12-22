// SPDX-License-Identifier: GPL-3.0-or-later
// game/campaign/sandbox.cpp - see sandbox.h
#include "game/campaign/sandbox.h"

#include "core/strings.h"

#include <algorithm>
#include <cstdlib>

namespace reborn {

namespace {

using Kind = SandboxOption::Kind;
using Group = SandboxOption::Group;

SandboxOption Slider(Group group, const char* key, const char* label, const char* help, int min, int max, int step,
                     int fallback, const char* prefix = "", const char* suffix = "", const char* minText = "") {
    SandboxOption o;
    o.key = key;
    o.label = label;
    o.help = help;
    o.group = group;
    o.kind = Kind::Slider;
    o.min = min;
    o.max = max;
    o.step = step;
    o.fallback = fallback;
    o.prefix = prefix;
    o.suffix = suffix;
    o.minText = minText;
    return o;
}

SandboxOption Toggle(Group group, const char* key, const char* label, const char* help, bool fallback) {
    SandboxOption o;
    o.key = key;
    o.label = label;
    o.help = help;
    o.group = group;
    o.kind = Kind::Toggle;
    o.max = 1;
    o.fallback = fallback ? 1 : 0;
    return o;
}

SandboxOption Choice(Group group, const char* key, const char* label, const char* help,
                     std::vector<std::string> choices, std::vector<std::string> names, const char* fallback) {
    SandboxOption o;
    o.key = key;
    o.label = label;
    o.help = help;
    o.group = group;
    o.kind = Kind::Choice;
    o.choices = std::move(choices);
    o.choiceNames = std::move(names);
    o.fallbackChoice = fallback;
    return o;
}

}  // namespace

const char* SandboxGroupName(SandboxOption::Group group) {
    switch (group) {
    case Group::Start: return "Your start";
    case Group::World: return "The city";
    case Group::Rivals: return "Rivals and economy";
    default: return "Goals";
    }
}

std::vector<SandboxOption> SandboxOptions(const std::vector<std::pair<std::string, std::string>>& menTypes,
                                          const std::vector<std::string>& cars) {
    std::vector<std::string> men = {"HENCHMAN"}, menNames = {"Henchman"};
    if (!menTypes.empty()) {
        men.clear();
        menNames.clear();
        for (const auto& [id, name] : menTypes) {
            men.push_back(id);
            menNames.push_back(name);
        }
    }
    std::vector<std::string> carIds = {"none"}, carNames = {"None"};
    for (const std::string& car : cars) {
        carIds.push_back(car);
        carNames.push_back(car);
    }
    return {
        // --- your start
        Choice(Group::Start, "start", "Starting style",
               "Arrival: a capo with jobs from the boss - force an attack on him to take his place. Boss: your own safehouse and "
               "two guards. Take him down: enough men to kill the boss at once.",
               {"arrival", "boss", "takedown"}, {"Arrival", "Be the boss", "Take him down"}, "arrival"),
        Slider(Group::Start, "money", "Money", "The money your family starts with.", 0, 100000, 1000, 15000, "$"),
        Slider(Group::Start, "men", "Men", "Men who stand with your boss when the game starts.", 0, 10, 1, 0),
        Choice(Group::Start, "mentype", "Their type", "What kind of men they are.", men, menNames, men.front().c_str()),
        Slider(Group::Start, "bullets", "Bullets", "Your ammunition at the start, compared with the map's.", 0, 500, 25, 100, "", " %"),
        Slider(Group::Start, "medikits", "Medikits", "Your medikits at the start, compared with the map's.", 0, 500, 25, 100, "", " %"),
        Slider(Group::Start, "businesses", "Businesses", "Businesses next to your safehouse that are yours from the start.", 0, 10, 1, 0),
        Choice(Group::Start, "car", "Car", "A car waiting at your safehouse.", carIds, carNames, "none"),
        // --- the city
        Choice(Group::World, "police", "Police", "Off: no street cops. Strong: two patrols at every police station.",
               {"off", "normal", "strong"}, {"Off", "Normal", "Strong"}, "normal"),
        Toggle(Group::World, "chief", "Chief of Police", "The Chief of Police and his visits to the families' safehouses.", true),
        Slider(Group::World, "people", "People", "How many people are in the streets, compared with the map's.", 0, 200, 10, 100, "", " %"),
        Slider(Group::World, "hour", "Start hour", "The hour of the day the game starts at.", -1, 23, 1, -1, "", ":00", "As the map"),
        Slider(Group::World, "clock", "Clock", "How fast the day passes. At 100 % a game hour takes 30 seconds, as in the original.", 0, 300, 25, 100,
               "", " %", "Stopped"),
        Choice(Group::World, "weather", "Weather", "As in SETTINGS, always the same, or changing with the day whatever SETTINGS say.",
               {"settings", "clear", "rain", "snow", "fog", "changing"}, {"As in settings", "Clear", "Rain", "Snow", "Fog", "Changing"},
               "settings"),
        Choice(Group::World, "fogofwar", "Fog of war",
               "Off: you see the whole city. See everything: also every man of the rivals, and what they are up to, on the maps.",
               {"default", "all", "off"}, {"Default", "See everything", "Off"}, "default"),
        // --- rivals and economy
        Slider(Group::Rivals, "rivalmoney", "Rival money", "The money every computer family starts with.", 0, 50000, 1000, 2000, "$"),
        Slider(Group::Rivals, "rivalmen", "Rival men", "How many men a computer family may hire, compared with the map's limit.", 25, 300, 25, 100,
               "", " %"),
        Toggle(Group::Rivals, "rivalsallied", "Rivals allied", "The computer families do not fight each other - only you.", false),
        Slider(Group::Rivals, "income", "Income", "What every business earns, for all families.", 25, 400, 25, 100, "", " %"),
        Slider(Group::Rivals, "menprice", "Price of men", "What hiring a man costs.", 25, 400, 25, 100, "", " %"),
        Slider(Group::Rivals, "weaponprice", "Price of weapons", "What the arms dealers ask.", 25, 400, 25, 100, "", " %"),
        // --- goals
        Toggle(Group::Goals, "goalfamilies", "Wipe out the rivals", "Goal: no other family is left.", true),
        Slider(Group::Goals, "goalbusinesses", "Own businesses", "Goal: this many businesses are yours.", 0, 100, 5, 0, "", "", "Off"),
        Toggle(Group::Goals, "goaldistrict", "Own a district", "Goal: every business of one district is yours.", false),
        Toggle(Group::Goals, "goalcity", "Own the city", "Goal: every business of the map is yours.", false),
        Slider(Group::Goals, "goalmoney", "Reach money", "Goal: your family has this much money.", 0, 2000000, 50000, 0, "$", "", "Off"),
        Slider(Group::Goals, "goaldays", "Survive days", "Goal: your boss is alive after this many game days (a day takes 12 minutes at 100 %).",
               0, 30, 1, 0, "", "", "Off"),
        Slider(Group::Goals, "timelimit", "Time limit", "Minutes of play to reach the goals in; after that the game is lost.", 0, 240, 10, 0, "",
               " min", "None"),
    };
}

SandboxRules::SandboxRules() {
    for (const SandboxOption& o : SandboxOptions())
        mValues[o.key] = o.kind == Kind::Choice ? o.fallbackChoice : std::to_string(o.fallback);
}

SandboxRules SandboxRules::FromIni(const IniFile& ini, bool* present) {
    SandboxRules rules;
    const IniFile::Section* section = ini.Find("sandbox");
    if (present) *present = section != nullptr;
    if (section)
        for (const auto& [key, value] : section->values) rules.Set(key, value);
    return rules;
}

std::string SandboxRules::Serialize() const {
    std::string text;
    for (const auto& [key, value] : mValues) text += (text.empty() ? "" : ";") + key + "=" + value;
    return text;
}

SandboxRules SandboxRules::Parse(const std::string& text) {
    SandboxRules rules;
    for (const std::string& pair : SplitList(text, ';'))
        if (const size_t eq = pair.find('='); eq != std::string::npos) rules.Set(pair.substr(0, eq), pair.substr(eq + 1));
    return rules;
}

std::string SandboxRules::IniText() const {
    std::string text = "[Sandbox]\n";
    for (const auto& [key, value] : mValues) text += key + " = " + value + "\n";
    return text;
}

int SandboxRules::Int(const std::string& key) const {
    const auto it = mValues.find(ToLower(key));
    return it == mValues.end() ? 0 : std::atoi(it->second.c_str());
}

std::string SandboxRules::Text(const std::string& key) const {
    const auto it = mValues.find(ToLower(key));
    return it == mValues.end() ? std::string() : it->second;
}

void SandboxRules::Set(const std::string& key, const std::string& value) {
    std::string k = ToLower(Trim(key)), v = Trim(value);
    // the switches these two choices were at first (saved games and profiles of 2026-12-14)
    if (k == "boss") {
        k = "start";
        v = v == "0" ? "boss" : "arrival";
    } else if (k == "fogofwar" && (v == "0" || v == "1")) {
        v = v == "0" ? "off" : "default";
    }
    if (!k.empty()) mValues[k] = v;
}

bool SandboxRules::HasGoal() const {
    return On("goalfamilies") || Int("goalbusinesses") > 0 || On("goaldistrict") || On("goalcity") || Int("goalmoney") > 0 ||
           Int("goaldays") > 0;
}

const std::vector<SandboxPreset>& SandboxPresets() {
    static const std::vector<SandboxPreset> presets = [] {
        std::vector<SandboxPreset> list;
        list.push_back({"Standard", "The Skirmish's rules: the map's start, and the last family standing wins.", SandboxRules()});
        SandboxRules rich;
        rich.Set("money", 60000);
        rich.Set("men", 4);
        rich.Set("mentype", "GUNMAN");
        rich.Set("bullets", 300);
        rich.Set("medikits", 300);
        rich.Set("businesses", 3);
        rich.Set("car", "towncar");
        list.push_back({"Rich start", "Money, four gunmen, three businesses and a car from the first minute.", rich});
        SandboxRules hard;
        hard.Set("money", 3000);
        hard.Set("bullets", 50);
        hard.Set("medikits", 50);
        hard.Set("police", "strong");
        hard.Set("rivalmoney", 15000);
        hard.Set("rivalmen", 200);
        hard.Set("rivalsallied", 1);
        hard.Set("income", 75);
        hard.Set("menprice", 150);
        list.push_back({"Hard times", "Little money, strong police, and rich rivals who stand together against you.", hard});
        SandboxRules builder;
        builder.Set("goalfamilies", 0);
        builder.Set("goalcity", 1);
        builder.Set("police", "off");
        builder.Set("chief", 0);
        builder.Set("rivalmen", 50);
        list.push_back({"Businessman", "No police and weak rivals: the goal is to own every business of the map.", builder});
        SandboxRules open;
        open.Set("goalfamilies", 0);
        open.Set("money", 30000);
        open.Set("fogofwar", "off");
        list.push_back({"Endless", "No goal and nobody wins: play as long as you like, with the whole city in view.", open});
        return list;
    }();
    return presets;
}

std::string SandboxValueText(const SandboxOption& option, const SandboxRules& rules) {
    switch (option.kind) {
    case Kind::Toggle: return rules.On(option.key) ? "On" : "Off";
    case Kind::Choice: {
        const std::string value = ToLower(rules.Text(option.key));
        for (size_t i = 0; i < option.choices.size(); ++i)
            if (ToLower(option.choices[i]) == value) return i < option.choiceNames.size() ? option.choiceNames[i] : option.choices[i];
        return rules.Text(option.key);
    }
    default: {
        const int value = rules.Int(option.key);
        if (value <= option.min && !option.minText.empty()) return option.minText;
        return option.prefix + std::to_string(value) + option.suffix;
    }
    }
}

}  // namespace reborn
