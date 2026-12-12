// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  modes/tactical/tactical_stances.cpp - Stances, the medikit by himself, the man under the mouse (milestone T.8)
// =====================================================================================================
//  Reborn's own (the original has only F5, hold fire). Per man, for the selected men:
//      stance      key K (Keys and mouse: "Stance") or the HUD's button right of the target button:
//                  normal      the original's: he shoots who comes within his weapon's reach, stays where he is
//                  aggressive  he goes after every enemy he sees (his VisualRange, as the computer's men do)
//                  defensive   he goes after attackers up to World::kDefendLeash (15 m) from where he was put
//                              (where he last stood idle), then back there - like a guard's leash (T.2)
//                  Hold fire (F5) stays as it is: a man who holds his fire does nothing by himself in any stance.
//      medikit     the HUD's button right of the stance: off -> below 30 % -> below 60 % of his health he uses a
//                  medikit of the family's stock by himself (World::UpdateStance, World::StartHealing)
//  Both are saved with the game ([UnitN] Stance, AutoMedikit); a game saved before has every man normal, off. The
//  HUD shows them on the men's pictures (a letter A / D, a green cross).
// =====================================================================================================
#include "modes/tactical/tactical_mode.h"
#include "modes/tactical/tactical_internal.h"

#include "core/localization.h"
#include "game/characters/character_library.h"
#include "game/characters/weapons.h"
#include "modes/view_helpers.h"
#include "ui/ui.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace reborn {

using namespace tactical;

namespace {

constexpr float kAutoMedikitSteps[] = {0.f, 0.3f, 0.6f};

/// "hoodlum_leader" -> "Hoodlum Leader" (the types' names are their ids).
std::string Pretty(const std::string& id) {
    std::string out;
    bool start = true;
    for (char c : id) {
        if (c == '_') c = ' ';
        out += start && c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : start || c < 'A' || c > 'Z' ? c : (char)(c - 'A' + 'a');
        start = c == ' ';
    }
    return out;
}

}  // namespace

std::string TacticalMode::StanceName(AgentStance stance) {
    switch (stance) {
    case AgentStance::Aggressive: return Tr("aggressive");
    case AgentStance::Defensive: return Tr("defensive");
    case AgentStance::Normal: break;
    }
    return Tr("normal");
}

void TacticalMode::StanceSelected() {
    std::vector<Agent*> men;
    for (Agent& a : mWorld.Agents())
        if (a.selected && a.alive && a.team == Team::Player && !a.busy) men.push_back(&a);
    if (men.empty()) return;
    // the next stance after the first man's; all of them take it
    const AgentStance next = (AgentStance)(((int)FirstSelected()->stance + 1) % 3);
    for (Agent* a : men) {
        a->stance = next;
        if (a->IsMoving() && a->targetId && !a->orderedAttack) {   // going after somebody by himself: he stops
            a->path.clear();
            a->pathIndex = 0;
        }
        // defensive: where he stands now or where he was sent, until he is sent elsewhere
        a->stancePost = a->IsMoving() ? a->path.back() : a->position;
        a->hasStancePost = true;
        a->leftPost = false;
    }
    Say(TrF("Stance: %1", {StanceName(next)}));
}

void TacticalMode::AutoMedikitSelected() {
    std::vector<Agent*> men;
    for (Agent& a : mWorld.Agents())
        if (a.selected && a.alive && a.team == Team::Player && !a.busy) men.push_back(&a);
    if (men.empty()) return;
    const float now = FirstSelected()->autoMedikit;
    size_t step = 0;
    while (step < std::size(kAutoMedikitSteps) && kAutoMedikitSteps[step] <= now + 0.01f) ++step;
    const float next = step < std::size(kAutoMedikitSteps) ? kAutoMedikitSteps[step] : 0.f;
    for (Agent* a : men) a->autoMedikit = next;
    Say(next > 0 ? TrF("Medikit by himself below %1 health", {std::to_string((int)std::lround(next * 100)) + "%"})
                 : Tr("Medikit by himself: off"));
}

void TacticalMode::DrawAgentTooltip(GameContext& ctx, const Agent& a) {
    // who he is, his weapon and his health, next to the cursor (the original shows only his health bar)
    if (!a.alive || a.removed || a.InVehicle() || !a.Fights() || !Seen(a.position)) return;
    if (a.team != Team::Player && a.hidden) return;
    Ui& ui = ctx.ui;
    const UiFont* font = ui.Font("impact", 17);
    std::vector<std::pair<std::string, UiColor>> lines;
    const UiColor gold{1, 0.82f, 0.35f, 1}, white{0.95f, 0.93f, 0.88f, 1}, dim{0.75f, 0.78f, 0.8f, 1};
    lines.push_back({a.name, gold});
    // his type (when his name is not just that) and whom he works for
    std::string kind = a.type ? Pretty(a.type->Name()) : std::string();
    if (kind == a.name) kind.clear();
    auto add = [&kind](const std::string& part) { kind += (kind.empty() ? "" : "  -  ") + part; };
    if (a.police) add(Tr("Police"));
    else if (a.Muscle()) add(Tr("a business's muscle"));
    else if (a.team != Team::Player && ActiveEconomy())
        if (const std::string family = mEconomy.FamilyName(Economy::FamilyOf(a)); !family.empty()) add(family);
    if (!kind.empty()) lines.push_back({kind, dim});
    std::string weapon = a.weapon ? Tr(a.weapon->name) : Tr("Fist");
    if (a.weapon && a.weapon->magazine > 0) weapon += "  " + std::to_string(a.ammo) + "/" + std::to_string(a.weapon->magazine);
    lines.push_back({weapon, white});
    lines.push_back({TrF("Health %1 / %2", {std::to_string((int)std::ceil(a.health)), std::to_string((int)a.maxHealth)}), white});
    if (a.team == Team::Player) {
        std::string orders = TrF("Stance: %1", {StanceName(a.stance)});
        if (a.holdFire) orders += "  -  " + Tr("Hold fire");
        if (a.autoMedikit > 0)
            orders += "  -  " + TrF("Medikit by himself below %1 health", {std::to_string((int)std::lround(a.autoMedikit * 100)) + "%"});
        lines.push_back({orders, dim});
    }
    float w = 0;
    for (const auto& entry : lines) w = std::max(w, ui.TextWidthRaw(font, entry.first));
    w += 16;
    const float lineHeight = 19.f, h = lineHeight * (float)lines.size() + 8;
    // below right of the arrow and its action icon; kept on the screen
    float x = ui.MouseX() + 24, y = ui.MouseY() + 34;
    x = std::min(x, ui.VisibleLeft() + ui.VisibleWidth() - w - 4);
    if (y + h > ui.VisibleTop() + ui.VisibleHeight() - 4) y = ui.MouseY() - h - 6;
    ui.Rect(x, y, w, h, {0, 0, 0, 0.72f});
    ui.Rect(x, y, w, 1, {1, 0.82f, 0.35f, 0.6f});
    float row = y + 4;
    for (const auto& [line, color] : lines) {
        ui.TextRaw(font, line, x + 8, row, color);
        row += lineHeight;
    }
}

}  // namespace reborn
