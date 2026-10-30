// modes/tactical_economy.cpp - TacticalMode: businesses, deals, hiring, the weapon shop (see tactical_mode.h, tactical_internal.h)
#include "modes/tactical_mode.h"
#include "modes/tactical_internal.h"

#include "audio/audio.h"
#include "core/original_text.h"
#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/character_library.h"
#include "game/level.h"
#include "game/profiles.h"
#include "game/save_game.h"
#include "game/scenario.h"
#include "game/weapons.h"
#include "modes/view_helpers.h"
#include "render/camera.h"
#include "render/lighting.h"
#include "render/renderer.h"
#include "ui/ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace reborn {

using namespace tactical;
// ================================================================================================ economy

void TacticalMode::StartEconomy(GameContext& ctx, const IniFile* save) {
    mEconomy.Init(ctx.level, mWorld, (uint32_t)ctx.scenario.ini.GetInt("units", "seed", 7) + 11);
    for (int id : mEconomy.BuildingsToOpen()) OpenBuildingNow(ctx, id);
    mEconomy.SetFamilyName(kPlayerFamily, mFamily.name);
    mEconomy.onCollect = [this](int family, int amount) {
        if (family != kPlayerFamily) return amount;
        const int kept = mFeatures.family ? mFamily.Share(amount) : amount;   // under Vincenzo: his money
        mFamily.money += kept;
        return kept;
    };
    if (save) {
        mEconomy.Read(*save);
    } else {
        // [Family] Owns = 24,92: businesses (any of their building ids) the family owns from the start
        for (const std::string& idText : SplitList(ctx.scenario.ini.Get("family", "owns")))
            if (Business* b = mEconomy.OfBuilding(std::atoi(idText.c_str()))) mEconomy.SetOwner(*b, kPlayerFamily);
    }
}

void TacticalMode::UpdateEconomy(GameContext& ctx, float dt) {
    (void)ctx;
    const float before = mWorldTime - dt;
    mEconomy.Update(dt, mWorldTime);
    if ((int)(before / 30.f) != (int)(mWorldTime / 30.f)) {   // a line in the log every 30 s (tests read it)
        int owned = 0, extorted = 0, ours = 0, made = 0;
        for (const Business& b : mEconomy.Businesses()) {
            owned += b.owner == kPlayerFamily;
            extorted += b.extortioner == kPlayerFamily;
            if (b.owner == kPlayerFamily || b.extortioner == kPlayerFamily) {
                ours += mEconomy.Customers(b.index);
                made += b.earnedTotal;
            }
        }
        int recruits = 0;
        for (const Business& b : mEconomy.Businesses()) recruits += (int)b.recruits.size();
        LogInfo("economy: %d customers (%d in your businesses), family money %d, %d owned, %d extorted, made %d, "
                "%d for hire, ammo %d", mEconomy.CustomersTotal(), ours, mFamily.money, owned, extorted, made, recruits,
                mFamily.ammo[0]);
    }
    for (const EconomyEvent& e : mEconomy.TakeEvents()) {
        if (e.family != kPlayerFamily) continue;
        const bool big = e.kind == EconomyEvent::Kind::Collected;
        mMoneyPops.push_back({e.position + Vec3(0, big ? 2.4f : 2.0f, 0), "+" + Dollars(e.amount), mTime, big});
        if (big) {
            GetAudio().PlaySound(kCollectSound, 0.7f);
            Say("Collected " + Dollars(e.amount));
        }
    }
    mMoneyPops.erase(std::remove_if(mMoneyPops.begin(), mMoneyPops.end(),
                                    [&](const MoneyPop& p) { return mTime - p.born > (p.big ? 2.5f : 1.4f); }),
                     mMoneyPops.end());

    std::vector<Business>& businesses = mEconomy.Businesses();
    auto manager = [&](int business) -> Agent* {
        if (business < 0 || business >= (int)businesses.size()) return nullptr;
        Agent* m = mWorld.FindAgent(businesses[business].storeManagerId);
        return m && m->alive ? m : nullptr;
    };
    // near the store manager: next to him, or at his counter (he usually stands behind a bar)
    auto unitsNear = [&](const Agent& m, float radius) {
        const Vec3 spot = businesses[mPendingDeal >= 0 ? mPendingDeal : mDealBusiness].customerSpot;
        for (int id : mDealUnits)
            if (const Agent* a = mWorld.FindAgent(id); a && a->alive && !a->InVehicle() &&
                (DistanceXZ(a->position, m.position) < radius || DistanceXZ(a->position, spot) < radius - 1.f))
                return true;
        return false;
    };
    // the men walk to the store manager; the dialog opens when one of them is there
    if (mPendingDeal >= 0) {
        Agent* m = manager(mPendingDeal);
        if (!m) {
            mPendingDeal = -1;
        } else if (unitsNear(*m, kDealDistance)) {
            mDealBusiness = mPendingDeal;
            mPendingDeal = -1;
            for (int id : mDealUnits)
                if (Agent* a = mWorld.FindAgent(id); a && DistanceXZ(a->position, m->position) < kDealDistance + 2.f) {
                    a->path.clear();
                    a->pathIndex = 0;
                }
        } else if (std::none_of(mDealUnits.begin(), mDealUnits.end(), [&](int id) {
                       const Agent* a = mWorld.FindAgent(id);
                       return a && a->alive && a->IsMoving();
                   })) {
            mPendingDeal = -1;
            Say("Can't get to the store manager");
        }
    }
    if (mDealBusiness >= 0) {
        Agent* m = manager(mDealBusiness);
        if (!m || !unitsNear(*m, kDealLeaveDistance)) mDealBusiness = -1;   // he is gone, or so are we
    }
}

void TacticalMode::OpenBusinessPanel(int business, const std::vector<int>* dealUnits) {
    mInfoBusiness = business;
    if (dealUnits && business >= 0) {
        mDealBusiness = business;
        mDealUnits = *dealUnits;
    }
}

bool TacticalMode::OverEconomyPanel(GameContext& ctx, int windowX, int windowY) const {
    if (!mFeatures.economy && mProposalRect.w <= 0) return false;
    float x, y;
    WindowToCanvas(ctx, windowX, windowY, x, y);
    for (const Rect& r : {mInfoRect, mDealRect, mHireRect, mShopRect, mProposalRect})
        if (r.w > 0 && x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h) return true;
    return false;
}

void TacticalMode::DrawMoneyPops(GameContext& ctx) {
    Ui& ui = ctx.ui;
    for (const MoneyPop& p : mMoneyPops) {
        const float age = mTime - p.born, life = p.big ? 2.5f : 1.4f;
        float x, y;
        if (!ProjectToCanvas(ctx, p.position + Vec3(0, age * (p.big ? 0.8f : 1.2f), 0), x, y)) continue;
        const float alpha = std::clamp((life - age) / 0.5f, 0.f, 1.f);
        const UiFont* font = ui.Font("impact", p.big ? 26 : 18);
        ui.TextCentered(font, p.text, x + 1.5f, y + 1.5f, {0, 0, 0, alpha * 0.7f});
        ui.TextCentered(font, p.text, x, y, p.big ? UiColor{0.45f, 1.f, 0.4f, alpha} : UiColor{1.f, 0.85f, 0.3f, alpha});
    }
}

void TacticalMode::DrawBusinessPanel(GameContext& ctx) {
    std::vector<Business>& businesses = mEconomy.Businesses();
    if (mInfoBusiness < 0 || mInfoBusiness >= (int)businesses.size()) return;
    const Business& b = businesses[mInfoBusiness];
    Ui& ui = ctx.ui;
    const float w = 360, h = 262;
    const float x = ui.VisibleLeft() + ui.VisibleWidth() - w - 12, y = 268;
    mInfoRect = {x, y, w, h};
    ui.Panel(x, y, w, h, b.Name());
    const UiFont* font = ui.Font(GetFontTable().Get("NPCDialog", "Texts"));
    const UiFont* small = ui.Font("impact", 16);
    const UiColor label{0.6f, 0.8f, 0.9f, 1}, value{0.95f, 0.93f, 0.88f, 1}, gold{1, 0.82f, 0.35f, 1};
    float row = y + 46;
    auto line = [&](const std::string& name, const std::string& text, UiColor color) {
        ui.Text(font, name, x + 16, row, label, 0.9f);
        ui.Text(font, text, x + 168, row, color, 0.9f);
        row += 23;
    };
    line("Kind", KindLabel(b.kind), value);
    if (b.MakesMoney()) {
        std::string spend = Dollars(b.frontPart->baseRevenue);
        if (b.backPart && b.backPart->baseRevenue > 0) spend += " / " + Dollars(b.backPart->baseRevenue) + " back";
        line("Customers spend", spend, value);
    } else {
        line("Customers", "none - makes no money", value);
    }
    line("Owner", b.owner == kNoFamily ? "nobody" : mEconomy.FamilyName(b.owner), b.owner == kPlayerFamily ? gold : value);
    line("Extorted by",
         b.extortioner == kNoFamily ? "nobody" : mEconomy.FamilyName(b.extortioner) + " (" + std::to_string(b.extortShare) + "%)",
         b.extortioner == kPlayerFamily ? gold : value);
    line("Take over", b.CanBeOwned() ? Dollars(b.Cost()) : "not possible", value);
    line("Made (10 min)", Dollars(b.earnedPeriod) + "   (" + std::to_string(mEconomy.Customers(b.index)) + " customers)", value);
    const int waiting = (b.owner == kPlayerFamily ? b.ownerTill : 0) + (b.extortioner == kPlayerFamily ? b.extortTill : 0);
    if (b.owner == kPlayerFamily || b.extortioner == kPlayerFamily)
        line("To collect", Dollars(waiting) + (waiting > 0 ? "  - send a man in" : ""), gold);
    const std::string hint = b.hasCounter ? "Right click the store manager with your men to deal with him"
                                          : "Nobody here to deal with";
    ui.Text(small, hint, x + 16, y + h - 30, {0.85f, 0.85f, 0.85f, 0.8f});
    // close (x) in the corner
    const float cx = x + w - 30, cy = y + 8;
    const bool hover = ui.Hover(cx, cy, 22, 22);
    ui.TextCentered(ui.Font("impact", 21), "X", cx + 11, cy, hover ? gold : value);
    if (hover && ui.Clicked()) mInfoBusiness = -1;
}

void TacticalMode::DrawDealDialog(GameContext& ctx) {
    std::vector<Business>& businesses = mEconomy.Businesses();
    if (mDealBusiness < 0 || mDealBusiness >= (int)businesses.size()) return;
    Business& b = businesses[mDealBusiness];
    Ui& ui = ctx.ui;
    // the original store manager dialog (512 x 256 artwork): picture on the left, the two offers as
    // cards, the red "never mind" bar at the bottom. Coordinates are in the artwork's pixels.
    // The box comes from the HUD layout ("DealDialog"), so it has the original's size next to the HUD.
    const HudLayout::CanvasRect box = HudBoxes().ToCanvas(HudBoxes().Box("DealDialog"));
    const float scale = box.w / 512, w = box.w, h = box.h, x = box.x, y = box.y;
    const float ts = scale / 0.9f;   // text scale
    HudBoxes().Claim(HudBoxes().Box("DealDialog"));
    mDealRect = {x, y, w, h};
    auto px = [&](float v) { return x + v * scale; };
    auto py = [&](float v) { return y + v * scale; };
    ui.Draw(ui.Image(kDealBackground), x, y, w, h);
    const UiFont* title = ui.Font("impact", 22);
    ui.TextCentered(title, b.frontPart->name.empty() ? "Store Manager" : b.frontPart->name, px(102), py(30), {1, 0.82f, 0.38f, 1}, ts);
    ui.TextCentered(title, "Store Manager", px(102), py(200), {0.95f, 0.95f, 0.95f, 1}, ts);

    // the two cards; the 256 x 256 card images hold the card in their upper left 148 x 188 pixels
    const DealState extort = mEconomy.CanExtort(b, kPlayerFamily);
    const DealState takeOver = mEconomy.CanTakeOver(b, kPlayerFamily, mFamily.money);
    const char* extortImage = extort == DealState::Possible      ? "dialog_npc_extort.png"
                              : extort == DealState::AlreadyDone ? "dialog_npc_alreadyextorted.png"
                                                                 : "dialog_npc_notpossibleextort.png";
    const char* takeOverImage = b.kind == BusinessKind::ArmsDealer    ? "dialog_npc_adtakeover.png"
                                : b.kind == BusinessKind::Residential ? "dialog_npc_retakeover.png"
                                                                      : "dialog_npc_takeover.png";
    const std::string folder = "data/user_interface/dialogs/";
    auto card = [&](const char* image, float cardX, bool enabled, const std::string& caption) {
        const float cx = px(cardX), cy = py(20), cw = 146 * scale, ch = 186 * scale;
        const bool hover = enabled && ui.Hover(cx, cy, cw, ch);
        const float shade = enabled ? (hover ? 1.f : 0.88f) : 0.45f;
        ui.Draw(ui.Image(folder + image), cx, cy, cw, ch, {shade, shade, shade, 1}, 0, 0, 148.f / 256.f, 188.f / 256.f);
        if (!caption.empty()) {
            ui.Rect(cx + 5 * scale, cy + ch - 23 * scale, cw - 10 * scale, 17 * scale, {0, 0, 0, 0.7f});
            ui.TextCentered(ui.Font("impact", 20), caption, cx + cw * 0.5f, cy + ch - 22 * scale, {1, 0.85f, 0.35f, 1}, ts);
        }
        if (hover) {
            const UiColor edge{1, 0.85f, 0.35f, 1};
            ui.Rect(cx, cy, cw, 2, edge);
            ui.Rect(cx, cy + ch - 2, cw, 2, edge);
            ui.Rect(cx, cy, 2, ch, edge);
            ui.Rect(cx + cw - 2, cy, 2, ch, edge);
        }
        return hover && ui.Clicked();
    };
    const std::string extortCaption = extort == DealState::Possible ? "25% of the takings" : "";
    std::string takeOverCaption = takeOver == DealState::AlreadyDone ? "YOURS"
                                  : takeOver == DealState::NotPossible ? "NOT POSSIBLE"
                                                                       : Dollars(b.Cost());
    if (takeOver == DealState::TooExpensive) takeOverCaption += " - too much";
    if (card(extortImage, 196, extort == DealState::Possible, extortCaption)) {
        mEconomy.StartExtortion(b, kPlayerFamily, 25);
        GetAudio().PlaySound(kOrderSound, 0.6f);
        Say("\"Alright, alright! 25% - you'll get it.\"  " + b.Name() + " pays you now");
        mDealBusiness = -1;
        return;
    }
    // an arms dealer you own sells you weapons ("TAKE OVER - lets you buy weapons")
    const bool shop = b.kind == BusinessKind::ArmsDealer && b.owner == kPlayerFamily && mFeatures.recruiting;
    if (shop) takeOverCaption = "BUY WEAPONS";
    if (card(takeOverImage, 350, takeOver == DealState::Possible || shop, takeOverCaption)) {
        if (shop) {
            mShopBusiness = b.index;
            mShopUnit = 0;
            for (int id : mDealUnits)
                if (const Agent* a = mWorld.FindAgent(id); a && a->alive && a->team == Team::Player) {
                    mShopUnit = id;
                    break;
                }
            mShopPage = mShopSelected = 0;
            mDealBusiness = -1;
            return;
        }
        mFamily.money -= b.Cost();
        mEconomy.SetOwner(b, kPlayerFamily);
        GetAudio().PlaySound(kCollectSound, 0.6f);
        Say("You are a partner in the " + b.Name() + " now (50%)");
        mDealBusiness = -1;
        return;
    }
    // "Never mind, I'm leaving!"
    const float bx = px(231), by = py(214), bw = 216 * scale, bh = 26 * scale;
    const bool hover = ui.Hover(bx, by, bw, bh);
    ui.TextCentered(ui.Font(GetFontTable().Get("NPCDialog", "Buttons")), "Never mind, I'm leaving!", bx + bw * 0.5f, by + 5 * scale,
                    hover ? UiColor{1, 0.9f, 0.5f, 1} : UiColor{1, 1, 1, 1}, ts);
    if (hover && ui.Clicked()) mDealBusiness = -1;
}

// ================================================================================================ leaders

void TacticalMode::UpdateLeaders(GameContext& ctx) {
    if (!mFeatures.family) return;
    leaders::Update(mFamily, mWorld, CapoId(), mPlayerIds);
    // the capo learns up to the map's limit ([Logic] MaxCapoXP above what he had when it began, 0x4f3f60)
    Agent* capo = mWorld.FindAgent(CapoId());
    if (!capo || !capo->alive) return;
    if (mCapoXpCap < 0) mCapoXpCap = capo->xp + std::max(0, ctx.level.Info().GetInt("logic", "maxcapoxp", 1000000));
    capo->maxXp = std::max(1, mCapoXpCap);
    if (capo->xp > mCapoXpCap) capo->xp = mCapoXpCap;
    if (capo->xp >= mCapoXpCap && !mCapoXpCapSaid && capo->team == Team::Player) {
        Say(OriginalText(text::kMaxXp));
        mCapoXpCapSaid = true;
    }
}

int TacticalMode::HeroExperience() const {
    const Agent* capo = mWorld.FindAgent(CapoId());
    return capo ? capo->xp : -1;
}

/// The recruiter learns: the man's hit points (0x4978f0). Reborn: the capo hires.
void TacticalMode::HiredBy(const Agent& recruit) {
    if (Agent* capo = mWorld.FindAgent(CapoId()); capo && capo->alive) mWorld.AddXp(*capo, recruit.health);
}

bool TacticalMode::CanLeadAnother(const Agent& recruit) const {
    const leaders::Count lead = PlayerLeaders();
    return leaders::IsSuperUnit(recruit.type) ? lead.CanAddSuperUnit() : lead.CanAddMan();
}

// ================================================================================================ recruiting

bool TacticalMode::HireOne() {
    Economy* economy = ActiveEconomy();
    if (!economy || !mFeatures.recruiting) return false;
    for (Business& b : economy->Businesses()) {
        if (!Economy::CanHireIn(b, 0)) continue;
        for (const Business::Recruit& r : b.recruits) {
            Agent* recruit = mWorld.FindAgent(r.agentId);
            if (!recruit || !recruit->alive) continue;
            if (!CanLeadAnother(*recruit)) continue;   // your leaders command as many men as they can
            const int cost = recruit->type->Stats().recruitCost;
            if (mFamily.money < cost) return false;
            // a man whose weapon has no ammunition in the family's stock is no help (Streetgirl: chemicals)
            const WeaponDef* weapon = recruit->weapon;
            if (weapon && weapon->NeedsAmmo() && mFamily.ammo[std::clamp(weapon->ammoPool, 0, 5)] < weapon->ammoUsage) continue;
            mFamily.money -= cost;
            economy->TakeRecruit(recruit->id);
            recruit->team = Team::Player;
            recruit->stationary = false;
            HiredBy(*recruit);
            mPlayerIds.push_back(recruit->id);
            LogInfo("hired %s for $%d in %s", recruit->type->Id().c_str(), cost, b.Name().c_str());
            return true;
        }
    }
    return false;
}

int TacticalMode::ReloadFromStock(Agent& agent, const WeaponDef& weapon) {
    // only your family pays, and only with the weapons system switched on
    if (!mFeatures.recruiting || agent.team != Team::Player || !weapon.NeedsAmmo()) return weapon.magazine;
    int& stock = mFamily.ammo[std::clamp(weapon.ammoPool, 0, Family::kAmmoTypes - 1)];
    const int rounds = std::min(weapon.magazine, stock / weapon.ammoUsage);
    stock -= rounds * weapon.ammoUsage;
    if (rounds <= 0 && !agent.outOfAmmo) Say(agent.name + " is out of ammunition!");
    return rounds;
}

void TacticalMode::QueueRecruitMarkers(GameContext& ctx) {
    if (!mFeatures.recruiting) return;
    const GpuModel* marker = ctx.renderer.Models().Get(kForHireModel);
    if (!marker) return;
    for (const Business& b : mEconomy.Businesses())
        for (const Business::Recruit& r : b.recruits) {
            const Agent* a = mWorld.FindAgent(r.agentId);
            if (!a || !a->alive) continue;
            DynamicDraw d;
            d.model = marker;
            for (const GpuLayer& layer : marker->layers) d.layers.push_back(&layer);
            const float bob = 0.08f * std::sin(mTime * 3.f + a->id);
            d.world = Mat4::Translate(a->position + Vec3(0, a->type->Height() + 0.35f + bob, 0)) * Mat4::RotateY(mTime * 1.5f);
            d.emissive = 1;
            ctx.renderer.dynamics.push_back(d);
        }
}

void TacticalMode::DrawRecruitLabels(GameContext& ctx) {
    if (!mFeatures.recruiting) return;
    Ui& ui = ctx.ui;
    const UiFont* font = ui.Font("impact", 15);
    for (const Business& b : mEconomy.Businesses())
        for (const Business::Recruit& r : b.recruits) {
            const Agent* a = mWorld.FindAgent(r.agentId);
            float x, y;
            if (!a || !a->alive || !Seen(a->position) ||
                !ProjectToCanvas(ctx, a->position + Vec3(0, a->type->Height() + 0.9f, 0), x, y))
                continue;
            const std::string text = "FOR HIRE " + Dollars(a->type->Stats().recruitCost);
            const float w = ui.TextWidth(font, text) + 10;
            ui.Rect(x - w * 0.5f, y - 2, w, 19, {0, 0, 0, 0.55f});
            ui.TextCentered(font, text, x, y, {1, 0.85f, 0.35f, 1});
        }
}

void TacticalMode::DrawHireDialog(GameContext& ctx) {
    if (mHireAgent == 0) return;
    Agent* recruit = mWorld.FindAgent(mHireAgent);
    if (!recruit || !recruit->alive || !mEconomy.HiringAt(mHireAgent)) {
        mHireAgent = 0;
        return;
    }
    Ui& ui = ctx.ui;
    const CharacterStats& stats = recruit->type->Stats();
    const std::string name = stats.uiName.empty() ? recruit->name : stats.uiName;
    const int cost = stats.recruitCost;
    const float w = 460, h = 176, x = (Ui::kCanvasWidth - w) * 0.5f, y = Ui::kCanvasHeight - h - 60;
    mHireRect = {x, y, w, h};
    // text 0x68905c (the original's tooltip)
    ui.Panel(x, y, w, h, "Hire " + name + " - Cost: " + Dollars(cost));
    const UiFont* font = ui.Font(GetFontTable().Get("NPCDialog", "Texts"));
    // your leaders command a limited number of men, specialists apart (game/leaders.h)
    const leaders::Count lead = PlayerLeaders();
    const bool special = leaders::IsSuperUnit(recruit->type);
    char line[160];
    std::snprintf(line, sizeof(line), "%d hit points, upkeep %d food%s.  %s: %d of %d.", (int)stats.hitPoints,
                  stats.foodUpkeep, stats.liquorCost > 0 ? (", " + std::to_string(stats.liquorCost) + " liquor").c_str() : "",
                  special ? "Specialists" : "Your men", special ? lead.superUnits : lead.men,
                  special ? leaders::kMaxSuperUnits : lead.capacity);
    ui.Text(font, line, x + 18, y + 48, {0.92f, 0.92f, 0.9f, 1}, 0.9f);
    const bool full = !CanLeadAnother(*recruit), poor = mFamily.money < cost;
    const std::string why = full ? "Your leaders cannot lead more men." : poor ? "Not enough money." : "";
    if (!why.empty()) ui.Text(font, why, x + 18, y + 74, {1, 0.45f, 0.35f, 1}, 0.9f);
    if (ui.Button("HIRE", x + 30, y + h - 58, 180, 40, !full && !poor)) {
        mFamily.money -= cost;
        mEconomy.TakeRecruit(recruit->id);
        recruit->team = Team::Player;
        recruit->stationary = false;
        HiredBy(*recruit);
        recruit->selected = true;
        recruit->name = name;
        mPlayerIds.push_back(recruit->id);
        GetAudio().PlaySound(kCollectSound, 0.6f);
        Say(name + " joins your gang");
        mHireAgent = 0;
        return;
    }
    if (ui.Button("NOT NOW", x + w - 210, y + h - 58, 180, 40)) mHireAgent = 0;
}

void TacticalMode::DrawWeaponShop(GameContext& ctx) {
    std::vector<Business>& businesses = mEconomy.Businesses();
    if (mShopBusiness < 0 || mShopBusiness >= (int)businesses.size()) return;
    Agent* unit = mWorld.FindAgent(mShopUnit);
    if (!unit || !unit->alive) {
        mShopBusiness = -1;
        return;
    }
    Ui& ui = ctx.ui;
    // what this man can carry ([AvailableWeapons] of his character) and the arms dealer sells (Cost > 0)
    std::vector<const WeaponDef*> offers;
    for (const std::string& id : unit->type->Stats().availableWeapons)
        if (const WeaponDef* w = GetWeapons().Get(id); w && w->cost > 0) offers.push_back(w);
    const int perPage = 3, pages = std::max(1, ((int)offers.size() + perPage - 1) / perPage);
    mShopPage = std::clamp(mShopPage, 0, pages - 1);
    mShopSelected = std::clamp(mShopSelected, 0, std::max(0, (int)offers.size() - 1));

    // the original window (512 x 512 artwork): portrait box, info box, description box, three weapon cards
    const float scale = 1.3f, w = 512 * scale, h = 456 * scale;
    const float x = (Ui::kCanvasWidth - w) * 0.5f, y = (Ui::kCanvasHeight - h) * 0.5f;
    mShopRect = {x, y, w, h};
    auto px = [&](float v) { return x + v * scale; };
    auto py = [&](float v) { return y + v * scale; };
    ui.Draw(ui.Image(kShopBackground), x, y, w, 512 * scale, {}, 0, 0, 1, 1);
    const UiFont* title = ui.Font("impact", 22);
    const UiFont* font = ui.Font(GetFontTable().Get("BuyWeapons", "Description"));
    const UiColor gold{1, 0.82f, 0.38f, 1}, text{0.92f, 0.94f, 0.96f, 1}, grey{0.7f, 0.75f, 0.8f, 1};

    // portrait box: who is buying
    ui.TextCentered(title, unit->name, px(105), py(30), gold);
    ui.TextCentered(font, "carries", px(105), py(70), grey);
    ui.TextCentered(font, unit->weapon ? unit->weapon->name : "nothing", px(105), py(92), text);
    ui.TextCentered(font, "Your money", px(105), py(150), grey);
    ui.TextCentered(title, Dollars(mFamily.money), px(105), py(172), gold);

    // info + description of the selected weapon
    const WeaponDef* selected = offers.empty() ? nullptr : offers[mShopSelected];
    if (selected) {
        ui.Text(title, selected->name, px(222), py(26), gold);
        ui.Text(font, selected->description, px(222), py(56), text, 0.9f);
        char stats[160];
        if (selected->magazine > 0)
            std::snprintf(stats, sizeof(stats), "Damage %d   Range %d m   Magazine %d", (int)selected->damage,
                          (int)selected->range, selected->magazine);
        else
            std::snprintf(stats, sizeof(stats), "Damage %d   close combat", (int)selected->damage);
        ui.Text(font, stats, px(222), py(82), text, 0.9f);
        ui.Text(title, Dollars(selected->cost), px(222), py(106), gold);
        ui.TextBox(font, selected->usedBy.empty() ? "" : "Used by " + selected->usedBy, px(222), py(166), 270 * scale, grey, 0.85f);
        if (selected->NeedsAmmo())
            ui.Text(font, "Family stock: " + std::to_string(mFamily.ammo[std::clamp(selected->ammoPool, 0, 5)]) + " rounds",
                    px(222), py(214), text, 0.85f);
    } else {
        ui.TextBox(font, unit->name + " cannot use the weapons sold here.", px(222), py(30), 270 * scale, text);
    }

    // the three cards of this page
    for (int i = 0; i < perPage; ++i) {
        const int index = mShopPage * perPage + i;
        if (index >= (int)offers.size()) break;
        const float cx = px(24 + i * 158.f), cy = py(256), cw = 154 * scale, ch = 154 * scale;
        const bool hover = ui.Hover(cx, cy, cw, ch);
        if (index == mShopSelected) ui.Draw(ui.Image(kShopMarker), cx, cy, cw, ch, {1, 0.85f, 0.35f, 1}, 0, 0, 156.f / 256.f, 156.f / 256.f);
        ui.TextBox(title, offers[index]->name, cx + 8, cy + 40, cw - 16, hover ? gold : text, 0.95f);
        ui.TextCentered(title, Dollars(offers[index]->cost), cx + cw * 0.5f, cy + ch - 30, gold);
        if (hover && ui.Clicked()) mShopSelected = index;
    }

    // buttons: < > pages, buy, ammunition box, exit
    const float by = py(418);
    if (pages > 1) {
        if (ui.Button("<", px(24), by, 50, 36, mShopPage > 0)) --mShopPage;
        if (ui.Button(">", px(24) + 58, by, 50, 36, mShopPage + 1 < pages)) ++mShopPage;
    }
    const bool canBuy = selected && mFamily.money >= selected->cost && unit->weapon != selected;
    if (ui.Button("BUY", px(150), by, 150, 36, canBuy)) {
        mFamily.money -= selected->cost;
        mWorld.GiveWeapon(*unit, selected->id);
        GetAudio().PlaySound(kCollectSound, 0.6f);
        Say(unit->name + " takes the " + selected->name);
    }
    if (ui.Button("AMMO +" + std::to_string(kAmmoBoxRounds) + "  " + Dollars(kAmmoBoxPrice), px(150) + 160, by, 200, 36,
                  mFamily.money >= kAmmoBoxPrice)) {
        mFamily.money -= kAmmoBoxPrice;
        mFamily.ammo[0] += kAmmoBoxRounds;
        for (Agent& a : mWorld.Agents()) a.outOfAmmo = a.outOfAmmo && a.team != Team::Player;
        Say("Ammunition delivered: " + std::to_string(kAmmoBoxRounds) + " rounds");
    }
    if (ui.Button("EXIT", px(400), by, 110, 36)) mShopBusiness = -1;
}

}  // namespace reborn
