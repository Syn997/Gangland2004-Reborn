// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  app/game_mode.h - Gameplay that runs inside a loaded level, chosen by a scenario's Type=
// =====================================================================================================
//  The App owns window, level, camera and renderer. A GameMode adds simulation, input and HUD on top.
//  Modes register themselves under a name, so adding one means adding one .cpp file:
//
//      class SniperMode : public GameMode {
//      public:
//          bool Start(GameContext& ctx) override { ... read ctx.scenario.ini ... }
//          void Update(GameContext& ctx, float dt) override { ... }
//      };
//      REBORN_REGISTER_GAME_MODE("sniper", SniperMode);
//
//  and a scenario with Type = sniper. Existing modes are in src/modes/.
// =====================================================================================================
#pragma once

#include "core/math_types.h"
#include "script/mod_event.h"

#include <SDL.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace reborn {

class IniFile;
class BuildingVisibility;
class Level;
class Renderer;
class SaveWriter;
class Ui;
struct RenderSettings;
struct RtsCamera;
struct Scenario;
namespace hof {
struct GameRecord;
}

/// In-game time of day.
struct GameClock {
    float hour = 12.f;    // 0..24
    float speed = 0.f;    // game hours per real second
    int day = 0;          // game days since the level started (the original's daylight table changes each day)
};

/// Everything a game mode may use. Valid from Start() until the mode is destroyed.
struct GameContext {
    Level& level;
    Renderer& renderer;
    RtsCamera& camera;
    RenderSettings& renderSettings;
    GameClock& clock;
    Ui& ui;
    const Scenario& scenario;
    SDL_Window* window;
    bool automatedTest;   // started with --shot: apply the scenario's [Test] section, no real input
    std::function<void()> returnToMenu;   // ends the scenario (e.g. after a mission is over)
    /// Asks the App to save the game ("autosave", "quicksave" ...); done after the current frame.
    std::function<void(const std::string& kind)> requestSave;
    /// Tells the App how a mission ended (campaign progress of the profile).
    std::function<void(bool won)> reportResult;
    /// Only during Start(): the saved game being loaded (null for a fresh start).
    const IniFile* restore = nullptr;
    int difficulty = 1;   // 0 easy, 1 normal, 2 hard (from the player's profile)
    float hudScale = 1;   // the player's HUD size (Settings: [Interface] HudScale; hud/hud_layout.h)
    bool fogOfWar = true;    // --no-fog-of-war (comparison captures: the original's camera saw more than Reborn's run)
    bool trainer = false;    // --trainer: your men take no damage, the others three times as much
    bool autopilot = true;   // automated tests: the chapter autopilot plays (--no-autopilot: comparison captures)
    bool debugOverlay = false;   // F11: Reborn's information bars on top of the original HUD
    bool keyDriving = false;     // Settings "Car driving": W A S D drive the selected car (Q.10)
    bool keysTurnMen = false;    // Settings "W A S D with men selected": the scroll keys turn the men (Q.10)
    int runOver = 1;             // Settings "Run people over": 0 nobody, 1 all but your men, 2 everybody (T.6)
    bool driveBy = true;         // Settings "Drive-by": your men shoot out of your cars (T.6)
    bool damageNumbers = false;  // Settings "Damage numbers": each hit's damage rises over the man (T.5)
    bool reinforce = false;      // Settings "Reinforcements": idle men run to a guarded business in a fight (T.2)
    /// T.4: P holds the game (a mode that RunsWhilePaused gets Update calls whose world stands still).
    bool paused = false;
    /// W.5: the pause menu is drawn over the HUD this frame (the men's speech texts stay hidden under it).
    bool menuOpen = false;
    /// T.4: at 2x / 3x the App calls Update several times a frame; only the last one feeds the renderer's lists.
    bool drawStep = true;
    /// Milestone P.2: how the buildings are shown this frame (for picking a building under the cursor).
    const BuildingVisibility* buildings = nullptr;
};

class GameMode {
public:
    virtual ~GameMode() = default;

    /// Called once after the level has loaded. Returning false only logs a warning.
    virtual bool Start(GameContext& ctx) { (void)ctx; return true; }
    /// Called every frame before drawing; fill ctx.renderer.characters / dynamics here
    /// (the App empties both lists right before calling this).
    virtual void Update(GameContext& ctx, float dt) { (void)ctx; (void)dt; }
    /// The people in the game (alive), for the frame-time report.
    virtual int PeopleCount() const { return 0; }
    /// 2D overlay on the 1024 x 768 canvas, after the App's top and bottom bars (if the mode keeps them).
    virtual void DrawHud(GameContext& ctx) { (void)ctx; }
    /// Return true to consume the event (the App then ignores it).
    virtual bool HandleEvent(GameContext& ctx, const SDL_Event& event) { (void)ctx; (void)event; return false; }
    /// Shown in the bottom bar.
    virtual std::string HelpLine() const {
        return "WASD scroll  -  wheel zoom  -  right drag rotate  -  T time  -  F12 screenshot  -  Esc menu";
    }
    /// True: the mode draws the original's HUD (hud/hud.h) and the App leaves out its own top and bottom
    /// bars (scenario name, clock, help line) unless the debug overlay is on (F11).
    virtual bool OwnsHud() const { return false; }
    /// T.4: true if the mode still wants Update calls while P holds the game (ctx.paused: its world must stand
    /// still); false: the App does not update it while paused.
    virtual bool RunsWhilePaused() const { return false; }
    /// T.4: simulation steps a frame (1 normal, 2 or 3 faster); each step is at most 0.1 s, as always.
    virtual int GameSpeed() const { return 1; }
    /// False hands the keyboard camera controls to the mode.
    virtual bool CameraControlsEnabled() const { return true; }
    /// True while W A S D / the arrows drive a car instead of scrolling (Q.10).
    virtual bool KeysDriveCar() const { return false; }
    /// True while the scroll keys turn the selected men instead of scrolling (Q.10, the original's W A S D).
    virtual bool KeysTurnMen() const { return false; }
    /// A tap of Space (Q.10): the view goes to the selection.
    virtual void CentreView(GameContext& ctx) { (void)ctx; }
    /// True while the mode plays its own music (the App then leaves the level's music alone).
    virtual bool OwnsMusic() const { return false; }
    /// True while the player's men fight: the App plays the level's [Sound] BattleMusic (App::UpdateMusic).
    virtual bool InBattle() const { return false; }
    /// True while the player is beaten (his capo dead): the App plays data/streams/gameover.ogg (App::UpdateMusic).
    virtual bool PlayerDefeated() const { return false; }
    /// The current objective, shown in the pause menu (the original's InGameLobby "Objective:"); empty if none.
    virtual std::string ObjectiveText() const { return ""; }
    /// Where the player's units are: a building one of them stands in is shown open
    /// (game/city/building_visibility.h).
    virtual void AppendViewers(std::vector<Vec3>& out) const { (void)out; }
    /// Milestone Q.2: buildings whose rooms the original shows without a man of yours inside (BuildingVisibility).
    virtual void AppendShownRooms(std::vector<int>& out) const { (void)out; }
    /// Buildings blown up (milestone 9D.9): drawn as burnt-out shells.
    virtual void AppendRuins(std::vector<int>& out) const { (void)out; }
    /// Milestone T.6: the level's static objects not to draw (street props knocked over; Renderer::SetHiddenObjects).
    virtual void AppendHiddenObjects(std::vector<int>& out) const { (void)out; }
    /// Polish milestone: whether somebody stands in each door (doors[i] valid where has[i]); fills `open`.
    virtual void DoorsInUse(const std::vector<Vec3>& doors, const std::vector<uint8_t>& has, std::vector<uint8_t>& open) const {
        (void)doors; (void)has; (void)open;
    }
    /// The street door of building `building` (at `door`) has just opened (Q.6: who came through may speak).
    virtual void DoorOpened(int building, const Vec3& door) { (void)building; (void)door; }

    // --- milestone T.7: what the mods' scripts may do (modes without your gang do nothing and return 0 / false)
    virtual int ModMoney() const { return 0; }
    virtual bool ModAddMoney(int amount) { (void)amount; return false; }
    /// Your men back to full health; returns how many were healed.
    virtual int ModHealAll() { return 0; }
    /// Your men take no damage / reload without using up the family's ammunition (until switched off or the game ends).
    virtual void ModSetGodMode(bool on) { (void)on; }
    virtual void ModSetInfiniteAmmo(bool on) { (void)on; }
    /// A man of this character type joins your gang next to your leader; returns his id (0: not possible).
    virtual int ModSpawnMan(GameContext& ctx, const std::string& type) { (void)ctx; (void)type; return 0; }
    /// A car of this type next to your leader (yours to drive); false if not possible.
    virtual bool ModSpawnCar(GameContext& ctx, const std::string& type) { (void)ctx; (void)type; return false; }
    /// A line in the game's message area.
    virtual void ModMessage(const std::string& text) { (void)text; }
    /// Hands over (and forgets) what happened since the last call.
    virtual void TakeModEvents(std::vector<ModEvent>& out) { (void)out; }

    // --- saving (see game/campaign/save_game.h). A mode that can be saved restores itself in Start() from
    //     ctx.restore, which holds everything it wrote in WriteSave().
    /// Whether the game can be saved right now; `reason` is shown to the player if not.
    virtual bool CanSave(std::string& reason) const {
        reason = "This scenario cannot be saved.";
        return false;
    }
    virtual void WriteSave(SaveWriter& out) { (void)out; }
    /// A short description of the moment for the save list (e.g. the current objective).
    virtual std::string SaveTitle() const { return ""; }
    /// Seconds of play, shown in the save list.
    virtual float PlayTime() const { return 0; }
    /// The experience of the player's hero (the capo) right now, -1 if the mode has none (campaign profile).
    virtual int HeroExperience() const { return -1; }
    /// Milestone 12: the capo's wife (character type, empty if none) and grown children (type, XP) at the end of a
    /// chapter, carried into the next one. False if the mode has no family.
    /// Super units the scripts unlocked in this game (world.addunlockedsuperunit; the challenges' rewards).
    virtual std::vector<std::string> UnlockedSuperUnits() const { return {}; }
    virtual bool CarriedFamily(std::string& spouseType, std::vector<std::pair<std::string, int>>& children) const {
        (void)spouseType; (void)children; return false;
    }
    /// Milestone 10.5: the game's statistics for the Hall of Fame (game/campaign/hall_of_fame.h), asked when the game stops
    /// (like gangland.exe's Game::StopGame); false if the mode keeps none (only skirmishes do).
    virtual bool GameStatistics(hof::GameRecord& out) const { (void)out; return false; }
};

class GameModeRegistry {
public:
    using Factory = std::function<std::unique_ptr<GameMode>()>;

    static void Register(const std::string& name, Factory factory);
    /// The mode registered under `name`, or the viewer if there is none.
    static std::unique_ptr<GameMode> Create(const std::string& name);
    static std::vector<std::string> Names();
};

/// Registers a GameMode class under a scenario type name at program start.
#define REBORN_REGISTER_GAME_MODE(name, ModeClass)                                                    \
    static const bool ModeClass##Registered = [] {                                                    \
        ::reborn::GameModeRegistry::Register(name, [] { return std::make_unique<ModeClass>(); });     \
        return true;                                                                                  \
    }()

}  // namespace reborn
