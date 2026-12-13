// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  hud/hud.h - The in-game HUD in the original's layout (the four corners, see hud_layout.h)
// =====================================================================================================
//      top left      the capo (portrait, health), up to three caposottos (child panels) and the men (32 px
//                    icons, health, what they do)
//      left column   money, medikits, explosives, chemicals, the three kinds of bullets (family stock); T.8: the
//                    police's wanted level of your family (Reborn)
//      top right     the minimap (milestone 8e) and the family's goods; T.8: the alert history's button
//      bottom left   the selected man: portrait, weapon and magazine, kills, the function bar, target button;
//                    T.8: his stance and his medikit by himself (Reborn)
//      bottom right  the boss's portrait (blinking eyes) and the info line; the phone while it rings
//      middle        on-screen messages
//
//  The HUD only draws: the game mode fills a HudState every frame and acts on the HudActions it gets
//  back (selecting a man, using a medikit ...). Pictures and fonts are the original's
//  (data/user_interface/..., data/user_interface/fonts.ini).
//
//      HudState state;  ... fill ...
//      HudActions actions = mHud.Draw(ctx.ui, state, ctx.hudScale);
//      if (actions.select) ...
//      if (mHud.Contains(mouseX, mouseY)) ... the click belongs to the HUD, not the city
// =====================================================================================================
#pragma once

#include "hud/hud_layout.h"

#include <array>
#include <string>
#include <utility>
#include <vector>

namespace reborn {

class CharacterType;
struct Agent;
struct WeaponDef;

/// One man on the HUD.
struct HudMan {
    const Agent* agent = nullptr;
    std::string status;   // leaderbar/statusicons/<status>.png ("driving", "patroling" ...), empty = none
};

struct HudGood {
    std::string icon;   // data/user_interface/resourcebar/<icon>.png
    int count = 0;
    std::string tooltip;
};

struct HudMessage {
    std::string text;
    float alpha = 1;
};

enum class HudFunction { None, Medikit, Reload, Crouch, PrimaryAttack, HoldFire, Target };

/// How many of the selected men crouch (the function bar's crouch button): none, all, or some of them.
enum class HudMix { None, All, Some };

struct HudState {
    // top left
    HudMan capo;                 // agent null: no leader bar
    unsigned capoPortrait = 0;   // GL texture of his live portrait (Renderer::PortraitTexture), 0 = his icon
    std::vector<HudMan> caposottos;              // the leaders under the capo (game/families/leaders.h), at most 3 shown
    std::vector<unsigned> caposottoPortraits;    // their live portraits, as capoPortrait
    std::vector<HudMan> crew;
    // the capo sits in a car (campaign review 2.9): the car's other seats lead his men's grid (nullptr = an empty seat,
    // a black box in a grey frame, as the original); his portrait carries the "DRIVING" label
    bool capoInCar = false;
    std::vector<const Agent*> capoCarSeats;
    // left column (family stock): shown when `showStock`
    bool showStock = false;
    int money = 0;
    float wanted = -1;           // T.8: the police's wanted level of your family (0 - 999; < 0: not shown)
    std::string wantedTooltip;
    std::array<int, 6> ammo{};   // the family's pools (game/families/family.h): 0-2 bullets, 3 medikits, 4 explosives, 5 chemicals
    int activePool = 0;          // the bullets the family fires (marked; 0 normal, 1 dum-dum, 2 explosive)
    // top right
    unsigned minimapTexture = 0;          // hud/minimap.h (0 = no minimap: ui.showminimap(false))
    std::vector<HudGood> goods;
    int alerts = -1;                      // T.8: the alert history's button: how many are listed (< 0: no button)
    bool alertNew = false;                // ... one came in the last seconds (it pulses)
    bool alertListOpen = false;
    std::string alertKey;                 // the key that opens the list, for the tooltip
    // bottom left
    std::vector<const Agent*> selected;   // the first one gets the big panel
    unsigned selectedPortrait = 0;        // his live portrait, 0 = his icon
    int selectedKills = 0;
    bool targetMode = false;              // the target button is pressed
    HudMix crouching = HudMix::None;      // the selected men crouch (F3)
    HudMix secondary = HudMix::None;      // ... use their secondary attack (F4)
    HudMix holdFire = HudMix::None;       // ... hold their fire (F5, as in the original)
    bool anySecondary = true;             // one of them has a secondary attack (the original shows place 3 only then)
    // a car of yours selected (campaign review 2.9, the original's bar for a car): place 0 lets everybody out, places
    // 1 - 3 stay empty, the people inside follow as icons
    bool car = false;
    std::vector<const Agent*> carPassengers;
    std::string carTooltip;               // the get-out button's help line
    // live portraits (agent id, texture) for the small icons of men whose type has no 32 x 32 icon (the heroes)
    std::vector<std::pair<int, unsigned>> iconPortraits;
    // T.8 (Reborn): the first selected man's stance (0 normal, 1 aggressive, 2 defensive; game/world/world.h
    // AgentStance) and the share of health below which he uses a medikit by himself (0: never)
    int stance = 0;
    float autoMedikit = 0;
    std::string stanceKey;                // the key that changes the stance ("K"), for the tooltip
    // bottom right
    std::string bossPortrait;             // data/user_interface/telephoneview/vincenzo.png; empty = none
    std::string infoLine;                 // TelephoneView InfoLine (gold)
    bool phoneRinging = false;
    // the family's own boss (boss modes NOBOSS and WAR, chapters 5 - 16): the original's TelephoneView takes the boss's
    // place - the golden telephone (telephoneview/phone_00.dds; ringing phone_00 - 02, on a call phoneoff.dds) and
    // over it "Tasks:" (text 0x689254) with up to two of your running jobs (gangland.exe 0x47fbd0, frame 0x5bc2ef)
    bool bossPhone = false;
    bool phoneOffHook = false;            // a call is open, or you took the receiver off
    std::vector<std::string> tasks;
    // middle
    std::vector<HudMessage> messages;
    float time = 0;                       // real seconds (animations)
};

struct HudActions {
    const Agent* select = nullptr;   // clicked a portrait / icon: select only him
    bool focus = false;              // ... double click: also look at him
    HudFunction function = HudFunction::None;
    bool bossClicked = false;        // the boss's portrait
    bool infoClicked = false;        // the health / experience bars under the selected man (P.6: his info window)
    bool phoneClicked = false;
    int bulletPoolClicked = -1;      // a bullet row of the stock column (0 normal, 1 dum-dum, 2 explosive)
    bool minimapClicked = false;     // ... at (minimapU, minimapV) of its picture (Minimap::ToWorld)
    float minimapU = 0, minimapV = 0;
    bool stanceClicked = false;      // T.8: the stance button (next stance) ...
    bool autoMedikitClicked = false; // ... the medikit-by-himself button
    bool alertsClicked = false;      // ... the alert history's button
    bool carLeaveClicked = false;    // the selected car's get-out button
};

class Hud {
public:
    HudActions Draw(Ui& ui, const HudState& state, float userScale);
    /// True if the window pixel lies on the HUD (as drawn last frame).
    bool Contains(int windowX, int windowY) const { return mLayout.Contains(windowX, windowY); }
    HudLayout& Layout() { return mLayout; }

    /// The 32 x 32 icon of a character type (functionbar/character_icons_32x32/<type>.png), empty if none.
    static std::string CharacterIcon(const CharacterType* type);
    /// The weapon's picture in the character panel (its AmmoIcon: characterinfo/<icon>.png).
    static std::string WeaponIcon(const WeaponDef* weapon);

private:
    void DrawLeaderBar(const HudState& state, HudActions& actions);
    void DrawStock(const HudState& state, HudActions& actions);
    void DrawGoods(const HudState& state);
    void DrawMinimap(const HudState& state, HudActions& actions);
    void DrawSelected(const HudState& state, HudActions& actions);
    void DrawCarBar(const HudState& state, HudActions& actions);
    /// A function bar place: its picture (empty: the place's dark box), pressed = the white corners; true when clicked.
    bool FunctionButton(const HudBox& box, const std::string& icon, const std::string& tooltip, bool pressed);
    void CrewCell(const Agent& agent, const HudBox& icon, const HudBox& health, const std::string& status, HudActions& actions);
    void DrawFunctionBar(const HudState& state, HudActions& actions);
    void DrawStanceButtons(const HudState& state, HudActions& actions);   // T.8
    void DrawAlertButton(const HudState& state, HudActions& actions);     // T.8
    void DrawBossCorner(const HudState& state, HudActions& actions);
    void DrawTelephone(const HudState& state, HudActions& actions);   // boss modes NOBOSS / WAR
    void DrawMessages(const HudState& state);
    /// The level stars and the yellow experience bar of a leader / the selected man (game/characters/character_levels.h).
    void LevelMarks(const Agent& agent, const HudBox& bar, const HudBox& star);
    void Portrait(const Agent& agent, unsigned picture, const std::string& frame, const HudBox& box, const HudBox& face,
                  const HudBox& health, bool selected);
    void ManClicked(const Agent* agent, HudActions& actions);
    /// A man's 32 x 32 icon (an empty blue box if the game has none for his type).
    void ManIcon(const Agent& agent, const HudBox& box, bool selected);
    /// T.8: his stance's letter and the medikit-by-himself cross on his picture.
    void StanceMark(const Agent& agent, const HudBox& box);

    HudLayout mLayout;
    Ui* mUi = nullptr;
    std::string mTooltip;
    const HudState* mState = nullptr;   // while Draw runs
    const Agent* mLastClicked = nullptr;
    float mLastClickTime = -10, mTime = 0;
    float mNextBlink = 3, mBlinkStart = -10;
};

}  // namespace reborn
