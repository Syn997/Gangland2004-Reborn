// =====================================================================================================
//  modes/mission_mode.cpp - Type = mission: the movement/combat sandbox driven by a Lua mission script
// =====================================================================================================
//  Everything of the movement mode (tactical_mode.h) plus a mission script (script/mission_script.h):
//
//      [Mission]
//      Script = missions/meeting_vincenzo.lua      relative to the scenario file, or a virtual path
//
//      [Test]                                       only for automated test runs (--shot)
//      Script = missions/meeting_vincenzo_autopilot.lua   plays the mission (runs next to it)
//
//  What the mission shows:
//      splash screens  the original full-screen story pictures, the game pauses until clicked
//      dialogs         the original boss dialog box; the game pauses until clicked
//      objectives      list at the top left (open / done / failed)
//      timer           countdown at the top
//      marker          pulsing target marker in the world, with the distance next to the objective
//      end screen      MISSION COMPLETE / MISSION FAILED, then back to the menu
//
//  If the whole gang dies the mission is lost even when the script does not check for it.
//
//  Saved games: the world (TacticalMode) plus objectives, timer, marker, kill count, mission time and
//  the script's stage and `state` table. Saving is refused while a splash screen, dialog or a stage's
//  setup is running.
// =====================================================================================================
#include "modes/tactical_mode.h"

#include "audio/audio.h"
#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/character_library.h"
#include "game/level.h"
#include "game/save_game.h"
#include "game/scenario.h"
#include "modes/view_helpers.h"
#include "render/camera.h"
#include "render/renderer.h"
#include "script/mission_script.h"
#include "ui/ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>

namespace fs = std::filesystem;

namespace reborn {

namespace {
const char* const kDialogBackground = "data/user_interface/dialogs/dialog_npc_background.png";
const char* const kWinBanner = "data/user_interface/winlose/winlarge.png";
const char* const kLoseBanner = "data/user_interface/winlose/loselarge.png";
const char* const kMarkerModel = "data/models/general/cursor/cursor_move.mmo";
const char* const kObjectiveSound = "data/sound/ui/click.wav";
constexpr float kTestModalSeconds = 4.5f;   // automated runs close splash screens and dialogs by themselves
constexpr float kDegrees = kPi / 180.f;
}  // namespace

class MissionMode : public TacticalMode, public MissionHost {
public:
    bool Start(GameContext& ctx) override {
        Bind(ctx);
        if (!TacticalMode::Start(ctx)) return false;
        mTestRun = ctx.automatedTest;
        auto previous = mWorld.onDeath;
        mWorld.onDeath = [this, previous](Agent& victim, Agent* killer) {
            if (previous) previous(victim, killer);
            if (victim.team == Team::Enemy) ++mKills;
        };

        mScript = std::make_unique<MissionScript>(*this);
        if (ctx.restore) RestoreMission(*ctx.restore);
        const IniFile& ini = ctx.scenario.ini;
        const std::string script = ResolvePath(ctx, ini.Get("mission", "script"));
        if (script.empty() || !mScript->Start(script)) {
            LogError("mission: no script ([Mission] Script = ...)");
            return false;
        }
        if (ctx.automatedTest && !ini.Get("test", "script").empty()) mScript->Start(ResolvePath(ctx, ini.Get("test", "script")));
        return true;
    }

    void Update(GameContext& ctx, float dt) override {
        Bind(ctx);
        mRealTime += dt;
        TacticalMode::Update(ctx, dt);   // the world stands still while a modal is open (TimeScale)
        QueueMarker(ctx);

        if (mTestRun && mModal.kind != Modal::None && mRealTime - mModal.openedAt > kTestModalSeconds) CloseModal(ctx);
        if (mModal.kind != Modal::None) return;

        mMissionTime += dt;
        if (mTimer > 0) mTimer = std::max(0.f, mTimer - dt);
        if (!mEnded) {
            mScript->Update();
            if (PlayerUnits().empty() && !mPlayerIds.empty()) EndMission(false, "The whole gang is dead.");
        }
    }

    bool HandleEvent(GameContext& ctx, const SDL_Event& e) override {
        if (mModal.kind != Modal::None) {
            const bool click = e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT;
            const bool key = e.type == SDL_KEYDOWN && (e.key.keysym.sym == SDLK_SPACE || e.key.keysym.sym == SDLK_RETURN);
            if ((click || key) && mRealTime - mModal.openedAt > 0.4f) CloseModal(ctx);
            return click || key;
        }
        return TacticalMode::HandleEvent(ctx, e);
    }

    void DrawHud(GameContext& ctx) override {
        TacticalMode::DrawHud(ctx);
        DrawObjectives(ctx);
        DrawTimer(ctx);
        DrawMessages(ctx);
        if (mModal.kind == Modal::Splash || mModal.kind == Modal::End) DrawSplash(ctx);
        if (mModal.kind == Modal::Dialog) DrawDialog(ctx);
    }

    std::string HelpLine() const override {
        return mModal.kind != Modal::None ? "Click or Space to continue" : TacticalMode::HelpLine();
    }
    bool CameraControlsEnabled() const override { return mModal.kind == Modal::None; }
    bool OwnsMusic() const override { return !mMusic.empty(); }

    // ======================================================================================== saving

    bool CanSave(std::string& reason) const override {
        if (mEnded) {
            reason = "The mission is over.";
            return false;
        }
        if (mModal.kind != Modal::None || !mScript->CanSave()) {
            reason = "You cannot save during a cutscene.";
            return false;
        }
        return TacticalMode::CanSave(reason);
    }

    void WriteSave(SaveWriter& out) override {
        TacticalMode::WriteSave(out);
        std::string stage, state;
        mScript->SaveState(stage, state);
        out.Section("Mission");
        out.Set("Stage", stage);
        out.Set("State", HexEncode(state));   // Lua source text, kept away from the ini parser
        out.Set("Time", mMissionTime);
        out.Set("Timer", mTimer);
        out.Set("Kills", mKills);
        out.Set("Marker", mMarkerVisible);
        out.Set("MarkerX", mMarkerPosition.x);
        out.Set("MarkerZ", mMarkerPosition.z);
        out.Set("CurrentObjective", mCurrentObjective);
        out.Set("Objectives", (int)mObjectives.size());
        for (size_t i = 0; i < mObjectives.size(); ++i) {
            const std::string key = "Objective" + std::to_string(i + 1);
            out.Set(key + "Id", mObjectives[i].id);
            out.Set(key + "Text", mObjectives[i].text);
            out.Set(key + "State", (int)mObjectives[i].state);
        }
    }

    std::string SaveTitle() const override {
        for (auto it = mObjectives.rbegin(); it != mObjectives.rend(); ++it)
            if (it->state == ObjectiveState::Open && it->id == mCurrentObjective) return it->text;
        return "";
    }
    float PlayTime() const override { return mMissionTime; }

    // ======================================================================================== MissionHost

    void ShowSplash(const std::string& image, const std::string& headline, const std::string& text,
                    const std::string& music) override {
        OpenModal(Modal::Splash, headline, image, text);
        if (!music.empty()) PlayMusic(music);
    }
    void ShowDialog(const std::string& speaker, const std::string& text, const std::string& portrait) override {
        OpenModal(Modal::Dialog, speaker, portrait, text);
    }
    bool ModalOpen() const override { return mModal.kind != Modal::None; }
    void ShowMessage(const std::string& text, float seconds) override {
        mMessages.push_back({text, mRealTime, seconds});
    }
    void SetObjective(const std::string& id, const std::string& text, ObjectiveState state) override {
        auto it = std::find_if(mObjectives.begin(), mObjectives.end(), [&](const Objective& o) { return o.id == id; });
        if (it == mObjectives.end()) it = mObjectives.insert(mObjectives.end(), {id, text, state});
        if (!text.empty()) it->text = text;
        if (it->state != state) GetAudio().PlaySound(kObjectiveSound, 0.6f);
        if (state == ObjectiveState::Open && !text.empty()) mCurrentObjective = id;   // the marker belongs to it
        it->state = state;
    }
    void SetTimer(float seconds) override { mTimer = seconds; }
    float TimeLeft() const override { return mTimer; }
    void SetMarker(bool visible, float x, float z) override {
        mMarkerVisible = visible;
        mMarkerPosition = Vec3(x, 0, z);
    }
    void SetCamera(float x, float z, float yaw, float pitch, float distance) override {
        mCamera->target = Vec3(x, 0, z);
        mCamera->yaw = yaw;
        mCamera->pitch = pitch;
        mCamera->distance = distance;
    }
    void PlayMusic(const std::string& path) override {
        mMusic = path;
        if (!path.empty()) GetAudio().PlayMusic(path);
    }
    void PlaySound(const std::string& path) override { GetAudio().PlaySound(path, 0.8f); }

    int Spawn(const std::string& type, const std::string& team, float x, float z, float facingDegrees,
              const std::string& weapon, const std::string& name) override {
        const std::string side = ToLower(team);
        const Team t = side == "player" ? Team::Player : side == "enemy" ? Team::Enemy
                       : side == "ally" ? Team::Ally : Team::Civilian;
        Agent* a = mWorld.Spawn(type, t, Vec3(x, 0, z), facingDegrees * kDegrees);
        if (!a) return 0;
        if (!weapon.empty()) mWorld.GiveWeapon(*a, weapon);
        if (!name.empty()) a->name = name;
        if (t == Team::Player) mPlayerIds.push_back(a->id);
        if (t == Team::Enemy) mEnemyIds.push_back(a->id);
        return a->id;
    }
    std::vector<int> PlayerUnits() override {
        std::vector<int> ids;
        for (int id : mPlayerIds)
            if (const Agent* a = mWorld.FindAgent(id); a && a->alive) ids.push_back(id);
        return ids;
    }
    bool IsAlive(int id) override {
        const Agent* a = mWorld.FindAgent(id);
        return a && a->alive;
    }
    bool Position(int id, float& x, float& z) override {
        const Agent* a = mWorld.FindAgent(id);
        if (!a) return false;
        x = a->position.x;
        z = a->position.z;
        return true;
    }
    void MoveTo(int id, float x, float z, bool run) override {
        if (Agent* a = mWorld.FindAgent(id)) {
            a->targetId = 0;
            a->orderedAttack = false;
            mWorld.MoveTo(*a, Vec3(x, 0, z), run);
        }
    }
    void Attack(int id, int targetId) override {
        Agent* a = mWorld.FindAgent(id);
        Agent* target = mWorld.FindAgent(targetId);
        if (a && target) mWorld.Attack(*a, *target, true);
    }
    void JoinPlayer(int id) override {
        Agent* a = mWorld.FindAgent(id);
        if (!a || a->team == Team::Player) return;
        a->team = Team::Player;
        mPlayerIds.push_back(id);
    }
    int EnemiesKilled() override { return mKills; }
    int CountNear(float x, float z, float radius, const std::string& team) override {
        const std::string side = ToLower(team);
        int count = 0;
        for (const Agent& a : mWorld.Agents()) {
            if (!a.alive || a.InVehicle() || DistanceXZ(a.position, Vec3(x, 0, z)) > radius) continue;
            const bool match = side == "any" || (side == "player" && a.team == Team::Player) ||
                               (side == "enemy" && a.team == Team::Enemy) || (side == "ally" && a.team == Team::Ally) ||
                               (side == "civilian" && a.team == Team::Civilian);
            if (match) ++count;
        }
        return count;
    }
    bool OpenBuilding(int buildingId) override { return OpenBuildingNow(*mContext, buildingId); }
    bool BuildingEntrance(int buildingId, float& x, float& z) override {
        Vec3 p;
        if (!mLevel->BuildingEntrance(buildingId, p)) return false;
        x = p.x;
        z = p.z;
        return true;
    }
    void EndMission(bool won, const std::string& text) override {
        if (mEnded) return;
        LogInfo("mission %s after %.0f s: %s", won ? "won" : "lost", mMissionTime, text.c_str());
        mEnded = true;
        mWon = won;
        if (mContext && mContext->reportResult) mContext->reportResult(won);
        OpenModal(Modal::End, "", "", text.empty() ? (won ? "Well done." : "Better luck next time.") : text);
    }
    // --- family
    void AddMoney(int amount) override { mFamily.money += amount; }
    int Money() override { return mFamily.money; }
    void AddAmmo(int pool, int amount) override {
        if (pool >= 0 && pool < Family::kAmmoTypes) mFamily.ammo[pool] = std::max(0, mFamily.ammo[pool] + amount);
    }
    int Ammo(int pool) override { return pool >= 0 && pool < Family::kAmmoTypes ? mFamily.ammo[pool] : 0; }
    void SetFamilyBoss(int id) override {
        mFamily.bossId = id;
        mFamily.bossIsNpc = true;
    }
    bool BuildingToWorld(int buildingId, float x, float y, float& worldX, float& worldZ) override {
        Vec3 p;
        if (!mLevel->BuildingToWorld(buildingId, x, y, p)) return false;
        worldX = p.x;
        worldZ = p.z;
        return true;
    }
    bool InOffice(int id, int buildingId) override {
        // the original sends the character to the building's work point (job type 7, "in office")
        Agent* a = mWorld.FindAgent(id);
        Vec3 point;
        int office = buildingId;
        if (!a || !mLevel->BusinessWorkPoint(buildingId, point, &office)) return false;
        OpenBuildingNow(*mContext, buildingId);   // the whole business must be walkable
        const int partner = mLevel->BuildingPartner(buildingId);
        if (partner >= 0) OpenBuildingNow(*mContext, partner);
        buildingId = office;
        // the work point is the middle of the object he works at (the telephone stand in the office):
        // he stands in front of it, on the room's side, facing it
        const Vec3 centre = mLevel->Buildings()[buildingId].centre;
        Vec3 toRoom(centre.x - point.x, 0, centre.z - point.z);
        const float length = std::max(0.001f, Length(toRoom));
        toRoom = toRoom * (1.f / length);
        constexpr float kInFront = 0.75f;
        a->path.clear();
        a->pathIndex = 0;
        a->position = Vec3(point.x + toRoom.x * kInFront, a->position.y, point.z + toRoom.z * kInFront);
        a->yaw = std::atan2(toRoom.x, toRoom.z);   // facing = -toRoom (towards the stand)
        a->idleState = "in_office";
        return true;
    }
    void SetDirection(int id, const std::string& direction) override {
        Agent* a = mWorld.FindAgent(id);
        if (!a) return;
        const std::string d = ToUpper(direction);
        a->yaw = d == "WEST" ? kPi * 0.5f : d == "EAST" ? -kPi * 0.5f : d == "SOUTH" ? kPi : 0.f;   // NORTH = -Z
    }
    void SetPosition(int id, float x, float z) override {
        if (Agent* a = mWorld.FindAgent(id)) {
            a->path.clear();
            a->pathIndex = 0;
            a->position = Vec3(x, a->position.y, z);
        }
    }

    void SetFamilyName(int player, const std::string& name) override {
        if (player == kPlayerFamily) mFamily.name = name;
        if (mEconomy.Ready()) mEconomy.SetFamilyName(player, name);
    }
    bool SetFeature(const std::string& name, bool on) override { return TacticalMode::SetFeature(*mContext, name, on); }
    bool HasFeature(const std::string& name) override { return TacticalMode::HasFeature(name); }
    Economy* GetEconomy() override { return ActiveEconomy(); }
    void ShowHire(int unitId) override { OpenHireDialog(unitId); }
    void ShowBusiness(int buildingId, bool deal) override {
        const Business* b = ActiveEconomy() ? mEconomy.OfBuilding(buildingId) : nullptr;
        const std::vector<int> units = PlayerUnits();
        OpenBusinessPanel(b ? b->index : -1, deal ? &units : nullptr);
    }

    std::string LevelSetting(const std::string& section, const std::string& key) override {
        return mLevel->Info().Get(section, key);
    }
    float MissionTime() const override { return mMissionTime; }
    void RequestSave(const std::string& kind) override {
        if (mContext && mContext->requestSave) mContext->requestSave(kind);
    }
    bool AutomatedTest() const override { return mTestRun; }

protected:
    bool PlayerInputEnabled() const override { return mModal.kind == Modal::None && !mEnded; }
    float TimeScale() const override { return mModal.kind == Modal::None ? 1.f : 0.f; }

private:
    enum class Modal { None, Splash, Dialog, End };
    struct ModalState {
        Modal kind = Modal::None;
        std::string title, image, text;   // title: the speaker of a dialog, the headline of a splash
        float openedAt = 0;
    };
    struct Objective {
        std::string id, text;
        ObjectiveState state;
    };
    struct Message {
        std::string text;
        float shownAt, seconds;
    };

    /// GameContext is rebuilt every frame by the App; keep pointers to the long-lived parts.
    void Bind(GameContext& ctx) {
        mContext = &ctx;
        mLevel = &ctx.level;
        mCamera = &ctx.camera;
    }

    /// Mission state from a saved game (the world itself is restored by TacticalMode::Start).
    void RestoreMission(const IniFile& save) {
        const IniFile::Section* m = save.Find("mission");
        if (!m) return;
        mMissionTime = m->GetFloat("time");
        mTimer = m->GetFloat("timer");
        mTimerWasShown = mTimer > 0;
        mKills = m->GetInt("kills");
        mMarkerVisible = m->GetInt("marker") != 0;
        mMarkerPosition = Vec3(m->GetFloat("markerx"), 0, m->GetFloat("markerz"));
        mCurrentObjective = SaveValue(*m, "currentobjective");
        const int count = m->GetInt("objectives");
        for (int i = 1; i <= count; ++i) {
            const std::string key = "objective" + std::to_string(i);
            mObjectives.push_back({SaveValue(*m, key + "id"), SaveValue(*m, key + "text"),
                                   (ObjectiveState)std::clamp(m->GetInt(key + "state"), 0, 2)});
        }
        mScript->PrepareResume(SaveValue(*m, "stage"), HexDecode(m->Get("state")));
        LogInfo("mission resumed at stage '%s' (%.0f s)", SaveValue(*m, "stage").c_str(), mMissionTime);
    }

    std::string ResolvePath(GameContext& ctx, const std::string& path) const {
        if (path.empty()) return path;
        // relative to the scenario file if it exists there, otherwise a virtual path
        const fs::path besideScenario = fs::u8path(ctx.scenario.file).parent_path() / fs::u8path(path);
        std::error_code ec;
        return fs::exists(besideScenario, ec) ? besideScenario.u8string() : path;
    }

    void OpenModal(Modal kind, const std::string& title, const std::string& image, const std::string& text) {
        mModal = {kind, title, image, text, mRealTime};
        for (Agent& a : mWorld.Agents()) a.selected = a.selected && a.team == Team::Player;
    }

    void CloseModal(GameContext& ctx) {
        const Modal closed = mModal.kind;
        mModal = ModalState{};
        if (mMusic.size() && closed == Modal::Splash) mMusic.clear();   // back to the level's music
        if (closed == Modal::End) ctx.returnToMenu();
    }

    // ------------------------------------------------------------------------------------------ drawing

    void DrawObjectives(GameContext& ctx) {
        if (mObjectives.empty()) return;
        Ui& ui = ctx.ui;
        const UiFont* title = ui.Font("impact", 19);
        const UiFont* font = ui.Font("palatinolinotype", 20);
        const float x = 12, width = 330;
        float y = 60;
        ui.Rect(x - 6, y - 6, width, 26 + 24.f * mObjectives.size(), {0, 0, 0, 0.55f});
        ui.Text(title, "OBJECTIVES", x, y, {1, 0.78f, 0.32f, 1});
        y += 24;
        for (const Objective& o : mObjectives) {
            const char* mark = o.state == ObjectiveState::Done ? "[x] " : o.state == ObjectiveState::Failed ? "[!] " : "[ ] ";
            const UiColor color = o.state == ObjectiveState::Done     ? UiColor{0.55f, 0.9f, 0.45f, 1}
                                  : o.state == ObjectiveState::Failed ? UiColor{1.f, 0.4f, 0.3f, 1}
                                                                      : UiColor{0.95f, 0.93f, 0.88f, 1};
            std::string line = mark + o.text;
            // distance to the marker, next to the objective it belongs to
            if (o.state == ObjectiveState::Open && mMarkerVisible && o.id == mCurrentObjective) {
                Vec3 centre;
                if (SelectionCentre(centre, true)) {
                    char distance[32];
                    std::snprintf(distance, sizeof(distance), "  (%d m)", (int)DistanceXZ(centre, mMarkerPosition));
                    line += distance;
                }
            }
            ui.Text(font, line, x, y, color, 0.85f);
            y += 24;
        }
    }

    /// The pulsing objective marker in the world (a world draw: queued in Update, before rendering).
    void QueueMarker(GameContext& ctx) {
        if (!mMarkerVisible) return;
        if (const GpuModel* marker = ctx.renderer.Models().Get(kMarkerModel)) {
            DynamicDraw d;
            d.model = marker;
            for (const GpuLayer& layer : marker->layers) d.layers.push_back(&layer);
            const float pulse = 1.6f + 0.5f * std::sin(mRealTime * 4.f);
            d.world = Mat4::Translate(mMarkerPosition + Vec3(0, 0.1f, 0)) * Mat4::Scale(pulse);
            d.blend = BlendMode::Additive;
            d.emissive = 1;
            d.tint = Vec3(1.f, 0.35f, 0.2f);
            ctx.renderer.dynamics.push_back(d);
        }
    }

    void DrawTimer(GameContext& ctx) {
        if (mTimer <= 0 && !mTimerWasShown) return;
        mTimerWasShown = mTimer > 0;
        char text[32];
        std::snprintf(text, sizeof(text), "%02d:%02d", (int)mTimer / 60, (int)mTimer % 60);
        const UiColor color = mTimer < 30 ? UiColor{1, 0.35f, 0.25f, 1} : UiColor{1, 0.9f, 0.6f, 1};
        ctx.ui.TextCentered(ctx.ui.Font("impact", 26), text, 512, 34, color);
    }

    void DrawMessages(GameContext& ctx) {
        float y = 120;
        for (const Message& m : mMessages) {
            const float age = mRealTime - m.shownAt;
            if (age < 0 || age > m.seconds) continue;
            const float alpha = std::min(1.f, (m.seconds - age) / 0.6f);
            ctx.ui.TextCentered(ctx.ui.Font("impact", 26), m.text, 512, y, {1, 0.85f, 0.35f, alpha});
            y += 32;
        }
    }

    void DrawSplash(GameContext& ctx) {
        Ui& ui = ctx.ui;
        ui.Rect(ui.VisibleLeft(), ui.VisibleTop(), ui.VisibleWidth(), ui.VisibleHeight(), {0, 0, 0, 0.85f});
        const UiImage* image = mModal.image.empty() ? nullptr : ui.Image(mModal.image);
        // the game's splash pictures use the upper 1024 x 768 of a 1024 x 1024 texture
        if (image) ui.Draw(image, 0, 0, Ui::kCanvasWidth, Ui::kCanvasHeight, {}, 0, 0, 1, 768.f / 1024.f);

        const UiFont* headline = ui.Font("impact", 29);
        const UiFont* body = ui.Font("palatinolinotype", 20);
        if (mModal.kind == Modal::End) {
            // the original "YOU WIN!" / "YOU LOSE!" lettering (512 x 128)
            if (const UiImage* banner = ui.Image(mWon ? kWinBanner : kLoseBanner))
                ui.Draw(banner, 512 - 384, 190, 768, 192);
            ui.TextCentered(headline, mWon ? "MISSION COMPLETE" : "MISSION FAILED", 512, 400, {1, 0.82f, 0.35f, 1});
            ui.TextCentered(body, mModal.text, 512, 450, {0.95f, 0.93f, 0.88f, 1});
            ui.TextCentered(ui.Font("impact", 21), "CLICK TO RETURN TO THE MENU", 512, 690,
                            {1, 0.85f, 0.4f, 0.6f + 0.4f * std::sin(mRealTime * 4)});
            return;
        }
        if (!mModal.text.empty() || !mModal.title.empty()) {
            ui.Rect(40, 480, 944, 236, {0, 0, 0, 0.62f});
            float y = 494;
            if (!mModal.title.empty()) {
                ui.Text(headline, mModal.title, 64, y, {1, 0.78f, 0.32f, 1});
                y += 40;
            }
            ui.TextBox(body, mModal.text, 64, y, 896, {0.95f, 0.93f, 0.88f, 1}, 0.95f);
        }
        ui.TextCentered(ui.Font("impact", 21), "CLICK TO CONTINUE", 512, 730,
                        {1, 0.85f, 0.4f, 0.6f + 0.4f * std::sin(mRealTime * 4)});
    }

    void DrawDialog(GameContext& ctx) {
        Ui& ui = ctx.ui;
        // the original NPC dialog box (512 x 256): picture frame on the left, text area on the right,
        // red button bar at the bottom. Coordinates below are in the artwork's pixels.
        const float scale = 1.5f, w = 512 * scale, h = 256 * scale;
        const float x = (Ui::kCanvasWidth - w) * 0.5f, y = Ui::kCanvasHeight - h - 40;
        auto at = [&](float px, float py) { return std::pair<float, float>(x + px * scale, y + py * scale); };
        ui.Rect(ui.VisibleLeft(), ui.VisibleTop(), ui.VisibleWidth(), ui.VisibleHeight(), {0, 0, 0, 0.35f});
        ui.Draw(ui.Image(kDialogBackground), x, y, w, h);
        if (!mModal.image.empty())
            if (const UiImage* portrait = ui.Image(mModal.image)) {
                const auto [px, py] = at(38, 100);
                ui.Draw(portrait, px, py, 128 * scale, 128 * scale);
            }
        const auto [nameX, nameY] = at(212, 16);
        const auto [textX, textY] = at(212, 44);
        const auto [okX, okY] = at(339, 219);
        ui.Text(ui.Font("impact", 26), mModal.title, nameX, nameY, {1, 0.82f, 0.38f, 1});
        ui.TextBox(ui.Font("palatinolinotype", 20), mModal.text, textX, textY, 286 * scale, {0.92f, 0.95f, 0.98f, 1},
                   0.82f);
        ui.TextCentered(ui.Font("impact", 21), "OK", okX, okY, {1, 0.95f, 0.85f, 1});
    }

    std::unique_ptr<MissionScript> mScript;
    GameContext* mContext = nullptr;   // valid during Start/Update/HandleEvent/DrawHud
    Level* mLevel = nullptr;
    RtsCamera* mCamera = nullptr;
    bool mTestRun = false, mEnded = false, mWon = false, mMarkerVisible = false, mTimerWasShown = false;
    float mRealTime = 0, mMissionTime = 0, mTimer = 0;
    int mKills = 0;
    Vec3 mMarkerPosition;
    std::string mMusic, mCurrentObjective;
    ModalState mModal;
    std::vector<Objective> mObjectives;
    std::vector<Message> mMessages;
};

REBORN_REGISTER_GAME_MODE("mission", MissionMode);

}  // namespace reborn
