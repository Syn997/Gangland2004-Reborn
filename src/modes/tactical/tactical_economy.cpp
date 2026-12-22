// SPDX-License-Identifier: GPL-3.0-or-later
// modes/tactical/tactical_economy.cpp - TacticalMode: businesses, deals, hiring, the weapon shop (see tactical_mode.h, tactical_internal.h)
#include "modes/tactical/tactical_mode.h"
#include "game/economy/price_rules.h"
#include "modes/tactical/tactical_internal.h"

#include "audio/audio.h"
#include "core/localization.h"
#include "core/original_text.h"
#include "core/ini_file.h"
#include "core/log.h"
#include "core/strings.h"
#include "game/characters/weapon_upgrades.h"
#include "game/characters/character_library.h"
#include "game/economy/goods.h"
#include "game/city/level.h"
#include "game/campaign/profiles.h"
#include "game/campaign/save_game.h"
#include "game/campaign/scenario.h"
#include "game/characters/weapons.h"
#include "modes/view_helpers.h"
#include "render/scene/camera.h"
#include "render/scene/lighting.h"
#include "render/renderer.h"
#include "ui/ui.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace reborn {

using namespace tactical;
// ================================================================================================ economy

void TacticalMode::StartEconomy(GameContext& ctx, const IniFile* save) {
    mEconomy.Init(ctx.level, mWorld, (uint32_t)ctx.scenario.ini.GetInt("units", "seed", 7) + 11);
    mEconomy.SetNoStoreManagers(ctx.level.Info().GetInt("logic", "nostoremanagers", 0) != 0);
    for (int id : mEconomy.BuildingsToOpen()) OpenBuildingNow(ctx, id);
    mEconomy.SetFamilyName(kPlayerFamily, mFamily.name);
    mEconomy.onCollect = [this](int family, int amount) {
        if (family != kPlayerFamily) {   // milestone 10.6: the rival families keep what their collectors bring home
            if (Family* f = mFamilySystem.Find(family)) f->money += amount;
            return amount;
        }
        const int kept = mFeatures.family ? mFamily.Share(amount) : amount;   // under Vincenzo: his money
        mFamily.money += kept;
        return kept;
    };
    // goods and the arms dealers' ammunition go into the families' stocks (game/economy/goods.h)
    mEconomy.onGoods = [this](int family, int type, int amount) {
        if (Family* f = mFamilySystem.Find(family); f && type > 0 && type < goods::kTypes) f->goods[(size_t)type] += amount;
    };
    mEconomy.onUseGoods = [this](int family, int type, int amount) {
        Family* f = mFamilySystem.Find(family);
        if (!f || type <= 0 || type >= goods::kTypes || f->goods[(size_t)type] < amount) return false;
        f->goods[(size_t)type] -= amount;
        return true;
    };
    mEconomy.onAmmo = [this](int family, int pool, int amount) {
        if (Family* f = mFamilySystem.Find(family); f && pool >= 0 && pool < Family::kAmmoTypes) f->ammo[(size_t)pool] += amount;
        if (family == kPlayerFamily)
            for (Agent& a : mWorld.Agents()) a.outOfAmmo = a.outOfAmmo && a.team != Team::Player;
    };
    if (save) {
        mEconomy.Read(*save);
    } else {
        // [Family] Owns = 24,92: businesses (any of their building ids) the family owns from the start
        for (const std::string& idText : SplitList(ctx.scenario.ini.Get("family", "owns")))
            if (Business* b = mEconomy.OfBuilding(std::atoi(idText.c_str()))) mEconomy.SetOwner(*b, kPlayerFamily);
        // [Test] Till = building id, dollars: money waiting in that business's till (the collector's test, P.5)
        if (ctx.automatedTest)
            if (const std::vector<std::string> till = SplitList(ctx.scenario.ini.Get("test", "till")); till.size() == 2)
                if (Business* b = mEconomy.OfBuilding(std::atoi(till[0].c_str()))) b->ownerTill += std::atoi(till[1].c_str());
        // [Test] RecruitOff = building id, type: recruitment of that type switched off there, its panel open (P.6)
        if (ctx.automatedTest)
            if (const std::vector<std::string> off = SplitList(ctx.scenario.ini.Get("test", "recruitoff")); off.size() == 2)
                if (Business* b = mEconomy.OfBuilding(std::atoi(off[0].c_str()))) {
                    b->SetRecruit(off[1], false);
                    mInfoBusiness = b->index;
                }
    }
}

void TacticalMode::UpdateEconomy(GameContext& ctx, float dt) {
    (void)ctx;
    const float before = mWorldTime - dt;
    mEconomy.Update(dt, mWorldTime);
    UpdateThieves();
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
        std::string stock;
        for (int type : mEconomy.AvailableGoods())
            stock += (stock.empty() ? "" : " ") + ToLower(goods::Name(type)) + " " + std::to_string(mFamily.goods[(size_t)type]);
        LogInfo("economy: %d customers (%d in your businesses), family money %d, %d owned, %d extorted, made %d, "
                "%d for hire, ammo %d, goods: %s", mEconomy.CustomersTotal(), ours, mFamily.money, owned, extorted, made, recruits,
                mFamily.ammo[0], stock.c_str());
    }
    for (const EconomyEvent& e : mEconomy.TakeEvents()) {
        if (e.family != kPlayerFamily) continue;
        const bool big = e.kind == EconomyEvent::Kind::Collected;
        if (!big) NoteIncome(e.business, e.amount);   // T.3: the empire's income a day
        mMoneyPops.push_back({e.position + Vec3(0, big ? 2.4f : 2.0f, 0), "+" + Dollars(e.amount), mTime, big});
        if (big) {
            GetAudio().PlaySound(kCollectSound, 0.7f);
            Say(TrF("Collected %1", {Dollars(e.amount)}));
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
            // he greets the men: your own manager his boss (29), anybody else's the strangers (21)
            mWorld.Say(*m, businesses[mDealBusiness].owner == kPlayerFamily ? speech::kHiBoss : speech::kStranger, true);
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
        if (!m || !m->alive) mDealBusiness = -1;   // he is gone; the men wait while the dialog is open (P.4)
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
    if (!mFeatures.economy && mProposalRect.w <= 0 && mCharInfoRect.w <= 0 && mAlertRect.w <= 0) return false;
    float x, y;
    WindowToCanvas(ctx, windowX, windowY, x, y);
    for (const Rect& r : {mInfoRect, mDealRect, mHireRect, mShopRect, mProposalRect, mCharInfoRect, mAlertRect})   // T.8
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
    int goodsType = 0;
    const int made = mEconomy.Production(b, goodsType);
    const bool showWorkers = !b.workerType.empty() && (b.owner != kNoFamily || b.extortioner != kNoFamily);
    const bool liquorSwitch = b.CanServeLiquor() && b.owner == kPlayerFamily;
    const bool boosted = b.boost > 1.005f && b.MakesMoney();
    // P.6: the recruit types of its tables, each switched on / off by its icon (the original's function bar, 0x428b20)
    std::vector<std::string> recruitTypes;
    if (mFeatures.recruiting && Economy::CanHireIn(b, kPlayerFamily) && !b.destroyed)
        for (const BusinessPart* part : {b.frontPart, b.backPart})
            if (part && part->tableRecruitSize > 0)
                for (const BusinessRecruit& r : part->recruits)
                    if (std::find(recruitTypes.begin(), recruitTypes.end(), ToUpper(r.type)) == recruitTypes.end())
                        recruitTypes.push_back(ToUpper(r.type));
    const bool recruitRow = !recruitTypes.empty();
    const bool safehouseRow = b.kind == BusinessKind::Safehouse && b.owner == kPlayerFamily && !b.destroyed;
    const float w = 360, h = 305 + 23.f * ((made > 0) + showWorkers + liquorSwitch + boosted + b.destroyed) +
                             (recruitRow ? 34.f : 0.f) + (safehouseRow ? 34.f : 0.f);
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
    if (b.destroyed) line("State", Tr("blown up"), gold);
    if (b.MakesMoney()) {
        std::string spend = Dollars(b.frontPart->baseRevenue);
        if (b.backPart && b.backPart->baseRevenue > 0) spend = TrF("%1 / %2 back", {spend, Dollars(b.backPart->baseRevenue)});
        line("Customers spend", spend, value);
    } else {
        line("Customers", "none - makes no money", value);
    }
    line("Owner", b.owner == kNoFamily ? "nobody" : Tr(mEconomy.FamilyName(b.owner)), b.owner == kPlayerFamily ? gold : value);
    line("Extorted by",
         b.extortioner == kNoFamily ? "nobody" : Tr(mEconomy.FamilyName(b.extortioner)) + " (" + std::to_string(b.extortShare) + "%)",
         b.extortioner == kPlayerFamily ? gold : value);
    line("Take over", b.CanBeOwned() ? Dollars(b.Cost()) : "not possible", value);
    line("Made (10 min)", TrF("%1   (%2 customers)", {Dollars(b.earnedPeriod), std::to_string(mEconomy.Customers(b.index))}), value);
    // businessmen and lawyers (milestone 9D.10): inside +InShopBoost, in office +InOfficeBoost for the family's own
    if (boosted) line("Income boost", TrF("+%1%", {std::to_string((int)std::lround((b.boost - 1.f) * 100.f))}), gold);
    if (const int muscle = mEconomy.MuscleReady(b); muscle > 0) line("Muscle", TrF("%1 men", {std::to_string(muscle)}), value);
    // goods: what it makes, its workers, the liquor switch (game/economy/goods.h)
    if (made > 0) line("Produces", TrF("%1 %2 every 3 s", {std::to_string(made), Tr(goods::DisplayName(goodsType))}), value);
    if (showWorkers) line("Workers", TrF("%1 of %2", {std::to_string(mEconomy.Workers(b)), std::to_string(b.workerSpots)}), value);
    if (liquorSwitch) {
        Business& own = businesses[mInfoBusiness];
        ui.Text(font, "Liquor", x + 16, row, label, 0.9f);
        if (ui.Button(own.serveLiquor ? "ON" : "OFF", x + 168, row - 2, 70, 22)) {
            own.serveLiquor = !own.serveLiquor;
            GetAudio().PlaySound(kOrderSound, 0.5f);
        }
        row += 23;
    }
    std::string recruitHint;
    if (recruitRow) {
        Business& own = businesses[mInfoBusiness];
        ui.Text(font, Tr("Recruits"), x + 16, row + 5, label, 0.9f);
        for (size_t i = 0; i < recruitTypes.size(); ++i) {
            const CharacterType* type = GetCharacters().Get(recruitTypes[i]);
            const std::string icon = Hud::CharacterIcon(type);
            const float ix = x + 168 + 34.f * (float)i, iy = row;
            const bool on = own.RecruitOn(recruitTypes[i]);
            const bool hover = ui.Pressable(ix, iy, 30, 30);
            if (!icon.empty()) ui.Draw(ui.Image(icon), ix, iy, 30, 30, on ? UiColor{1, 1, 1, 1} : UiColor{0.55f, 0.55f, 0.55f, 1});
            else ui.Rect(ix, iy, 30, 30, {0.05f, 0.12f, 0.2f, 1});
            if (!on) ui.Draw(ui.Image("data/user_interface/functionbar/overlays/disabled.png"), ix, iy, 30, 30);
            if (hover) {
                const std::string name = type && !type->Stats().uiName.empty() ? type->Stats().uiName : recruitTypes[i];
                recruitHint = OriginalFormat(on ? text::kDisableRecruit : text::kEnableRecruit, {Tr(name)});
                if (ui.Clicked()) {
                    own.SetRecruit(recruitTypes[i], !on);
                    GetAudio().PlaySound(kOrderSound, 0.5f);
                    LogInfo("economy: recruitment of %s in %s %s", recruitTypes[i].c_str(), own.Name().c_str(), on ? "off" : "on");
                }
            }
        }
        row += 34;
    }
    if (safehouseRow) {
        ui.Text(font, Tr("Safehouse"), x + 16, row + 5, label, 0.9f);
        DrawSafehouseRow(ctx, businesses[mInfoBusiness], x + 168, row, recruitHint);
        row += 34;
    }
    const int waiting = (b.owner == kPlayerFamily ? b.ownerTill : 0) + (b.extortioner == kPlayerFamily ? b.extortTill : 0);
    if (b.owner == kPlayerFamily || b.extortioner == kPlayerFamily)
        line("To collect", waiting > 0 ? TrF("%1  - send a man in", {Dollars(waiting)}) : Dollars(waiting), gold);
    // the original's help line for the liquor switch (0x428b20)
    const std::string hint = !recruitHint.empty() ? recruitHint
                             : liquorSwitch     ? OriginalText(text::kHelpLiquor)
                             : b.hasCounter ? Tr("Right click the store manager with your men to deal with him")
                                            : Tr("Nobody here to deal with");
    // the hint wraps inside the panel; the box reserves two lines, and the text sits on the bottom edge whatever its length
    const float hintLine = 19.f;
    const float hintLines = (float)std::max<size_t>(1, ui.WrapText(small, hint, w - 32).size());
    ui.TextBox(small, hint, x + 16, y + h - 12 - hintLines * hintLine, w - 32, {0.85f, 0.85f, 0.85f, 0.8f}, 1.f, hintLine);
    // close (x) in the corner
    const float cx = x + w - 30, cy = y + 8;
    const bool hover = ui.Pressable(cx, cy, 22, 22);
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
        const bool hover = ui.Pressable(cx, cy, cw, ch, enabled);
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
    if (takeOver == DealState::TooExpensive) takeOverCaption = TrF("%1 - too much", {takeOverCaption});
    if (card(extortImage, 196, extort == DealState::Possible, extortCaption)) {
        GetAudio().PlaySound(kOrderSound, 0.6f);
        Agent* dealer = DealingMan(b);
        if (dealer) mWorld.Say(*dealer, speech::kDemandPay, true);   // your man asks for the money (13)
        if (dealer && !mEconomy.Agrees(b, *dealer, false)) {   // his muscle stands by: he refuses and they attack
            Say(TrF("The store manager of the %1 refuses - his muscle attacks!", {Tr(b.Name())}));
            mDealBusiness = -1;
            return;
        }
        mEconomy.StartExtortion(b, kPlayerFamily, 25);
        if (const Agent* manager = mWorld.FindAgent(b.storeManagerId)) {
            if (dealer) mWorld.SayAfter(*manager, speech::kPayUp, *dealer, true);   // after your man's demand
            else mWorld.Say(*manager, speech::kPayUp, true);
        }
        Say(TrF("\"Alright, alright! 25% - you'll get it.\"  %1 pays you now", {Tr(b.Name())}));
        mDealBusiness = -1;
        return;
    }
    // an arms dealer you own sells you weapons (what the take-over offers)
    const bool shop = b.kind == BusinessKind::ArmsDealer && b.owner == kPlayerFamily && mFeatures.recruiting;
    if (shop) takeOverCaption = "BUY WEAPONS";
    if (card(takeOverImage, 350, takeOver == DealState::Possible || shop, takeOverCaption)) {
        if (shop) {
            // the window serves the men who came and the ones you have selected (0x4078d0)
            mShopBusiness = b.index;
            mShopUnits.clear();
            for (int id : mDealUnits)
                if (const Agent* a = mWorld.FindAgent(id); a && a->alive && a->team == Team::Player) mShopUnits.push_back(id);
            for (const Agent& a : mWorld.Agents())
                if (a.alive && a.selected && a.team == Team::Player &&
                    std::find(mShopUnits.begin(), mShopUnits.end(), a.id) == mShopUnits.end())
                    mShopUnits.push_back(a.id);
            mShopType.clear();
            mShopPage = mShopSelected = 0;
            mDealBusiness = -1;
            return;
        }
        Agent* dealer = DealingMan(b);
        if (dealer) mWorld.Say(*dealer, speech::kDemandHalf, true);   // your man asks for half (14)
        if (dealer && !mEconomy.Agrees(b, *dealer, true)) {   // 80 % with muscle standing by (0x495620)
            Say(TrF("The store manager of the %1 refuses - his muscle attacks!", {Tr(b.Name())}));
            mDealBusiness = -1;
            return;
        }
        mFamily.money -= b.Cost();
        mEconomy.SetOwner(b, kPlayerFamily);
        GetAudio().PlaySound(kCollectSound, 0.6f);
        if (const Agent* manager = mWorld.FindAgent(b.storeManagerId)) {
            if (dealer) mWorld.SayAfter(*manager, speech::kTakeHalf, *dealer, true);   // after your man's demand
            else mWorld.Say(*manager, speech::kTakeHalf, true);
        }
        Say(TrF("You are a partner in the %1 now (50%)", {Tr(b.Name())}));
        mDealBusiness = -1;
        return;
    }
    // your man leaves him alone
    const float bx = px(231), by = py(214), bw = 216 * scale, bh = 26 * scale;
    const bool hover = ui.Pressable(bx, by, bw, bh);
    ui.TextCentered(ui.Font(GetFontTable().Get("NPCDialog", "Buttons")), "Never mind, I'm leaving!", bx + bw * 0.5f, by + 5 * scale,
                    hover ? UiColor{1, 0.9f, 0.5f, 1} : UiColor{1, 1, 1, 1}, ts);
    if (hover && ui.Clicked()) {
        if (const Agent* manager = mWorld.FindAgent(b.storeManagerId)) mWorld.Say(*manager, speech::kNeverMind, true);
        mDealBusiness = -1;
    }
}

Agent* TacticalMode::DealingMan(const Business& b) {
    // the one of the men who came who stands closest to the store manager
    const Agent* manager = mWorld.FindAgent(b.storeManagerId);
    Agent* best = nullptr;
    for (int id : mDealUnits)
        if (Agent* a = mWorld.FindAgent(id); a && a->alive && a->team == Team::Player &&
                                              (!best || !manager || DistanceXZ(a->position, manager->position) < DistanceXZ(best->position, manager->position)))
            best = a;
    return best;
}

// ================================================================================================ thieves

void TacticalMode::UpdateThieves() {
    // a THIEF inside another family's business for 15 s takes his share of its liquor and ammunition (0x4a46f0);
    // he takes it once, then has to leave and come back
    for (Agent& a : mWorld.Agents()) {
        if (!a.alive || a.removed || a.InVehicle() || ToUpper(a.type->Id()) != "THIEF") continue;
        const int family = Economy::FamilyOf(a);
        const Business* b = family == kNoFamily ? nullptr : mEconomy.At(a.position);
        if (!b || b->owner == kNoFamily || b->owner == family) {
            a.stealSince = -1;
            continue;
        }
        if (a.stealSince == -2 || a.IsMoving()) continue;   // done here / still walking
        if (a.stealSince < 0) {
            a.stealSince = mWorldTime;
            mWorld.Say(a, speech::kStealing);   // the thief starts (47)
        }
        if (mWorldTime - a.stealSince < goods::kStealSeconds) continue;
        a.stealSince = -2;
        Family* victim = mFamilySystem.Find(b->owner);
        Family* thief = mFamilySystem.Find(family);
        if (!victim || !thief) continue;
        const float share = a.type->Stats().stealPercent[(size_t)std::clamp(a.level, 0, 5)] * 0.01f;
        const int liquor = (int)(victim->goods[goods::kLiquor] * share);
        victim->goods[goods::kLiquor] -= liquor;
        thief->goods[goods::kLiquor] += liquor;
        int ammo = 0;
        for (size_t pool = 0; pool < victim->ammo.size(); ++pool) {
            const int n = (int)(victim->ammo[pool] * share);
            victim->ammo[pool] -= n;
            thief->ammo[pool] += n;
            ammo += n;
        }
        LogInfo("thief %s stole %d liquor and %d ammunition in %s", a.name.c_str(), liquor, ammo, b->Name().c_str());
        if (b->owner == kPlayerFamily) ResourcesLost(liquor + ammo);   // the Hall of Shame's Resources Lost
        if (family != kPlayerFamily) continue;
        if (liquor > 0) Say(OriginalFormat(text::kStoleLiquor, {std::to_string(liquor)}));
        if (ammo > 0) Say(OriginalFormat(text::kStoleAmmo, {std::to_string(ammo)}));
        if (liquor == 0 && ammo == 0) Say(OriginalText(text::kNothingToSteal));
        else mWorld.Say(a, speech::kStolen, true);   // the thief got something (93, 0x4a4d95)
    }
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

bool TacticalMode::CarriedFamily(std::string& spouseType, std::vector<std::pair<std::string, int>>& children) const {
    // milestone 12 (the original's EndOfLevel 0x5095c0): the wife if she lives and is married, then up to three
    // children - grown ones as they are, small ones as the men they grow into ("ConvertChild")
    spouseType.clear();
    children.clear();
    if (!mDynastyStarted) return true;
    if (const Agent* wife = mWorld.FindAgent(mDynasty.SpouseId()); wife && wife->alive && mDynasty.Married())
        spouseType = wife->type->Id();
    for (int id : mDynasty.Grown())
        if (const Agent* a = mWorld.FindAgent(id); a && a->alive && children.size() < 3) children.push_back({a->type->Id(), a->xp});
    for (const Dynasty::Child& c : mDynasty.Children())
        if (const Agent* a = mWorld.FindAgent(c.id); a && a->alive && children.size() < 3)
            children.push_back({Dynasty::GrownTypeOf(c.type), c.xp});
    return true;
}

/// The recruiter learns: the man's hit points (0x4978f0). Reborn: the capo hires.
void TacticalMode::HiredBy(const Agent& recruit) {
    if (Agent* capo = mWorld.FindAgent(CapoId()); capo && capo->alive) mWorld.AddXp(*capo, recruit.health);
}

bool TacticalMode::CanLeadAnother(const Agent& recruit) const {
    const leaders::Count lead = PlayerLeaders();
    return leaders::IsSuperUnit(World::HireType(recruit)) ? lead.CanAddSuperUnit() : lead.CanAddMan();   // W.2a: as whom he joins
}

// W.4b: hit to hire - a prospect (W.2a: at a table or in the street; the original's is the prospect's own
// take-damage) hit by one of your men joins your gang for nothing with the chance damage x 0.007, if your leaders can
// command another; the hitter learns his hit points (as the recruiter does, 0x4978f0) and the hit does no harm. He
// joins after the agents' update (JoinHitHires), as his hidden type. In a conquest game he counts as recruited
// (ConquestMode::AdoptPlayerUnits).
bool TacticalMode::HitForHire(Agent& victim, Agent& attacker, float amount) {
    constexpr float kChancePerDamage = 0.007f;
    if (HitHirePending(victim.id)) return true;   // he joins somebody already
    Economy* economy = ActiveEconomy();
    if (!economy || !mFeatures.recruiting || attacker.team != Team::Player || !attacker.alive) return false;
    if (victim.team != Team::Civilian || victim.prospectType.empty() || !victim.alive ||
        !economy->HirableHere(victim) || !CanLeadAnother(victim))   // not in the street (Reborn)
        return false;
    if (mHireRandom.Next01() >= std::min(1.f, amount * kChancePerDamage)) return false;
    victim.targetId = 0;
    mHitHires.push_back({victim.id, attacker.id, kPlayerFamily, amount});
    return true;
}

void TacticalMode::JoinHitHires() {
    if (mHitHires.empty()) return;
    const std::vector<HitHire> hires = std::move(mHitHires);
    mHitHires.clear();
    Economy* economy = ActiveEconomy();
    for (const HitHire& h : hires) {
        Agent* victim = mWorld.FindAgent(h.victim);
        Agent* attacker = mWorld.FindAgent(h.attacker);
        if (!economy || !victim || !victim->alive || victim->team != Team::Civilian || victim->prospectType.empty()) continue;
        if (h.family == kPlayerFamily && !CanLeadAnother(*victim)) continue;
        Agent* man = economy->TakeHired(*victim);
        if (!man) continue;
        if (h.family != kPlayerFamily) {
            JoinFamilyByHit(*man, attacker, h.family, h.amount);
            continue;
        }
        const CharacterStats& stats = man->type->Stats();
        const std::string name = stats.uiName.empty() ? man->name : stats.uiName;
        man->team = Team::Player;
        man->stationary = false;
        man->name = name;
        man->targetId = 0;
        if (attacker && attacker->alive) {
            mWorld.AddXp(*attacker, man->health);
            if (attacker->targetId == h.victim) {
                attacker->targetId = 0;
                attacker->orderedAttack = false;
            }
        }
        mPlayerIds.push_back(man->id);
        mWorld.Say(*man, speech::kHired, true);
        GetAudio().PlaySound(kCollectSound, 0.6f);
        Say(TrF("%1 joins your gang", {Tr(name)}));
        LogInfo("hit to hire: %s wins a %s for your gang (%.0f damage)", attacker ? attacker->name.c_str() : "?",
                man->type->Id().c_str(), h.amount);
    }
}

// ================================================================================================ recruiting

bool TacticalMode::HireOne() {
    Economy* economy = ActiveEconomy();
    if (!economy || !mFeatures.recruiting) return false;
    for (Business& b : economy->Businesses()) {
        if (!Economy::CanHireIn(b, kPlayerFamily) || b.destroyed) continue;   // W.4: only at your own tables
        for (const Business::Recruit& r : b.recruits) {
            Agent* recruit = mWorld.FindAgent(r.agentId);
            if (!recruit || !recruit->alive) continue;
            if (!CanLeadAnother(*recruit)) continue;   // your leaders command as many men as they can
            const CharacterType* type = World::HireType(*recruit);   // W.2a: a prospect is hired as his hidden type
            const int cost = GamePrices().Hire(type->Stats().recruitCost);
            if (mFamily.money < cost) return false;
            // a man whose weapon has no ammunition in the family's stock is no help (Streetgirl: chemicals)
            const WeaponDef* weapon = World::StartWeapon(*type);
            if (weapon && weapon->NeedsAmmo() && mFamily.ammo[std::clamp(weapon->ammoPool, 0, 5)] < weapon->ammoUsage) continue;
            recruit = economy->TakeHired(*recruit);
            if (!recruit) return false;
            mFamily.money -= cost;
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
    agent.bulletPool = 0;
    if (!weapon.NeedsAmmo()) return weapon.magazine;
    int pool = std::clamp(weapon.ammoPool, 0, Family::kAmmoTypes - 1);
    if (agent.team != Team::Player) {
        // the others (0x4aaf60): a man of a family shoots from its stock (mission and AI families alike) ...
        if (Family* f = agent.family > 0 ? mFamilySystem.Find(agent.family) : nullptr) {
            if (weapon.UsesBulletType()) agent.bulletPool = pool = f->bulletPool;   // the family's bullets (Q.10)
            int& stock = f->ammo[(size_t)pool];
            const int rounds = std::min(weapon.magazine, stock / weapon.ammoUsage);
            stock -= rounds * weapon.ammoUsage;
            return rounds;
        }
        // ... one without a family has bullets without end, as in the original - Reborn: but only a few explosives
        // and gas grenades (no endless dynamite or gas)
        if (pool != kExplosivesPool && pool != kChemicalsPool) return weapon.magazine;
        if (agent.ownThrows < 0) agent.ownThrows = kOwnThrowMagazines * weapon.magazine * weapon.ammoUsage;
        const int rounds = std::min(weapon.magazine, agent.ownThrows / weapon.ammoUsage);
        agent.ownThrows -= rounds * weapon.ammoUsage;
        if (rounds <= 0 && !agent.outOfAmmo) LogInfo("%s has no %s left", agent.name.c_str(), weapon.id.c_str());
        return rounds;
    }
    if (weapon.UsesBulletType()) {   // the bullets you chose (Q.10, X)
        // Reborn: the special ones used up, the family goes back to normal bullets (the original's men stand there
        // out of ammunition until you press X)
        if (mFeatures.recruiting && mFamily.bulletPool != 0 && mFamily.ammo[(size_t)mFamily.bulletPool] < weapon.ammoUsage &&
            mFamily.ammo[0] >= weapon.ammoUsage) {
            mFamily.bulletPool = 0;
            Say(Tr("Special bullets used up - back to normal bullets"));
        }
        agent.bulletPool = pool = mFamily.bulletPool;
    }
    // your family pays only with the weapons system switched on
    if (!mFeatures.recruiting || mModInfiniteAmmo) return weapon.magazine;   // (or a mod's gang.setinfiniteammo)
    int& stock = mFamily.ammo[(size_t)pool];
    const int rounds = std::min(weapon.magazine, stock / weapon.ammoUsage);
    stock -= rounds * weapon.ammoUsage;
    if (rounds <= 0 && !agent.outOfAmmo) Say(TrF("%1 is out of ammunition!", {Tr(agent.name)}));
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
            d.world = Mat4::Translate(a->position + Vec3(0, a->Look()->Height() + 0.35f + bob, 0)) * Mat4::RotateY(mTime * 1.5f);
            d.emissive = 1;
            ctx.renderer.dynamics.push_back(d);
        }
}

// Milestone P.1: like the original, the price shows only under the cursor - its hover text "Hire %s - Cost: $%d"
// (gangland.exe 0x47efd0, text 0x68905c) next to the mouse; the men for hire carry the for_hire model above their heads
// (QueueRecruitMarkers). Before, Reborn wrote a label over every one of them, which showed through closed roofs.
namespace {
/// The name a man for hire is offered under - W.2a: a prospect's hidden type's.
std::string HireName(const Agent& a) {
    const CharacterType* type = World::HireType(a);
    if (!type->Stats().uiName.empty()) return type->Stats().uiName;
    return a.prospectType.empty() ? a.name : type->Name();
}
}  // namespace

void TacticalMode::DrawRecruitLabels(GameContext& ctx) {
    if (!mFeatures.recruiting || !PlayerInputEnabled()) return;
    const Agent* a = mWorld.FindAgent(mWorld.Highlighted());
    if (!a || !a->alive || !mEconomy.HiringAt(a->id, kPlayerFamily)) return;   // W.4: not at a rival's table
    Ui& ui = ctx.ui;
    const UiFont* font = ui.Font("impact", 15);
    const CharacterStats& stats = World::HireType(*a)->Stats();   // W.2a: the prospect's hidden type
    const std::string text = TrF("Hire %1 - Cost: %2", {Tr(HireName(*a)), Dollars(GamePrices().Hire(stats.recruitCost))});
    const float w = ui.TextWidth(font, text) + 12;
    float x = ui.MouseX() + 22, y = ui.MouseY() + 30;
    x = std::min(x, ui.VisibleLeft() + ui.VisibleWidth() - w - 4);   // milestone Q.5: the screen's edge on wide screens
    ui.Rect(x, y - 2, w, 20, {0, 0, 0, 0.7f});
    ui.Text(font, text, x + 6, y, {1, 0.85f, 0.35f, 1});
}

void TacticalMode::DrawHireDialog(GameContext& ctx) {
    if (mHireAgent == 0) return;
    Agent* recruit = mWorld.FindAgent(mHireAgent);
    if (!recruit || !recruit->alive || !mEconomy.HiringAt(mHireAgent, kPlayerFamily)) {
        mHireAgent = 0;
        return;
    }
    Ui& ui = ctx.ui;
    const CharacterType* type = World::HireType(*recruit);   // W.2a: a prospect shows his hidden type
    const CharacterStats& stats = type->Stats();
    const std::string name = HireName(*recruit);
    const int cost = GamePrices().Hire(stats.recruitCost);
    const float w = 460, h = 176, x = (Ui::kCanvasWidth - w) * 0.5f, y = Ui::kCanvasHeight - h - 60;
    mHireRect = {x, y, w, h};
    // text 0x68905c (the original's tooltip)
    ui.Panel(x, y, w, h, TrF("Hire %1 - Cost: %2", {Tr(name), Dollars(cost)}));
    const UiFont* font = ui.Font(GetFontTable().Get("NPCDialog", "Texts"));
    // your leaders command a limited number of men, specialists apart (game/families/leaders.h)
    const leaders::Count lead = PlayerLeaders();
    const bool special = leaders::IsSuperUnit(type);
    const std::string upkeep = stats.liquorCost > 0
                                   ? TrF("%1 hit points, upkeep %2 food, %3 liquor.", {std::to_string((int)stats.hitPoints), std::to_string(stats.foodUpkeep), std::to_string(stats.liquorCost)})
                                   : TrF("%1 hit points, upkeep %2 food.", {std::to_string((int)stats.hitPoints), std::to_string(stats.foodUpkeep)});
    const std::string count = TrF(special ? "Specialists: %1 of %2." : "Your men: %1 of %2.",
                                  {std::to_string(special ? lead.superUnits : lead.men),
                                   std::to_string(special ? leaders::kMaxSuperUnits : lead.capacity)});
    ui.Text(font, upkeep + "  " + count, x + 18, y + 48, {0.92f, 0.92f, 0.9f, 1}, 0.9f);
    const bool full = !CanLeadAnother(*recruit), poor = mFamily.money < cost;
    const std::string why = full ? "Your leaders cannot lead more men." : poor ? "Not enough money." : "";
    if (!why.empty()) ui.Text(font, why, x + 18, y + 74, {1, 0.45f, 0.35f, 1}, 0.9f);
    if (ui.Button("HIRE", x + 30, y + h - 58, 180, 40, !full && !poor)) {
        recruit = mEconomy.TakeHired(*recruit);   // W.2a: he becomes his hidden type on the spot (0x497a65)
        mHireAgent = 0;
        if (!recruit) return;
        mFamily.money -= cost;
        recruit->team = Team::Player;
        recruit->stationary = false;
        HiredBy(*recruit);
        recruit->selected = true;
        recruit->name = name;
        mPlayerIds.push_back(recruit->id);
        mWorld.Say(*recruit, speech::kHired, true);   // 0x4bc117: the hire dialog's Accept
        GetAudio().PlaySound(kCollectSound, 0.6f);
        Say(TrF("%1 joins your gang", {Tr(name)}));
        mHireAgent = 0;
        return;
    }
    if (ui.Button("NOT NOW", x + w - 210, y + h - 58, 180, 40)) mHireAgent = 0;
}

// ================================================================================================ the safehouse

namespace {
/// The original's help line without its function key ("[F1] Lock door" -> "Lock door"): Reborn's keys differ.
std::string WithoutKey(const std::string& help) {
    const size_t close = help.find("] ");
    return help.size() > 1 && help[0] == '[' && close != std::string::npos ? help.substr(close + 2) : help;
}
}  // namespace

void TacticalMode::DrawSafehouseRow(GameContext& ctx, Business& b, float x, float y, std::string& hint) {
    Ui& ui = ctx.ui;
    const std::string folder = "data/user_interface/functionbar/";
    bool allLocked = true;   // 0x429bd3: "Stand down" when every safehouse of the family is locked
    for (const Business& s : mEconomy.Businesses())
        if (s.kind == BusinessKind::Safehouse && s.owner == kPlayerFamily && !s.destroyed) allLocked = allLocked && s.locked;
    const float wait = std::max(0.f, mContractReadyAt - mWorldTime);
    const bool canContract = wait <= 0 && mFamily.money >= kContractCost;
    const bool autoAttack = mWorld.AutoAttack(kPlayerFamily);
    struct Icon {
        std::string image;
        std::string help;
        bool on;
    };
    char clock[32];
    std::snprintf(clock, sizeof clock, " [%02d:%02d]", (int)wait / 60, (int)wait % 60);
    const Icon icons[4] = {
        {"lock_door", OriginalText(b.locked ? text::kHelpUnlockDoor : text::kHelpLockDoor), b.locked},
        {"matresses", OriginalText(allLocked ? text::kHelpStandDown : text::kHelpMattresses), allLocked},
        {canContract ? "contract" : "contract_disabled",
         OriginalText(text::kHelpContract) + " (" + Dollars(kContractCost) + ")" + (wait > 0 ? std::string(clock) : ""), mContractMode},
        {autoAttack ? "attack" : "hold_fire", OriginalText(text::kHelpFamilyAttack), !autoAttack},
    };
    for (int i = 0; i < 4; ++i) {
        const float ix = x + 34.f * (float)i;
        const bool hover = ui.Pressable(ix, y, 30, 30, i != 2 || canContract);
        ui.Draw(ui.Image(folder + icons[i].image + ".png"), ix, y, 30, 30, hover ? UiColor{1, 1, 1, 1} : UiColor{0.88f, 0.88f, 0.88f, 1});
        if (icons[i].on) ui.Draw(ui.Image("data/user_interface/ammobar/ammomarker.png"), ix - 3, y - 3, 36, 36);
        if (!hover) continue;
        hint = WithoutKey(icons[i].help);
        if (!ui.Clicked()) continue;
        GetAudio().PlaySound(kOrderSound, 0.5f);
        switch (i) {
        case 0:
            b.locked = !b.locked;
            LogInfo("safehouse: %s %s", b.Name().c_str(), b.locked ? "locked" : "unlocked");
            break;
        case 1:   // to the mattresses: every safehouse locked (the boss calls it, 11) / stand down: all open again
            for (Business& s : mEconomy.Businesses())
                if (s.kind == BusinessKind::Safehouse && s.owner == kPlayerFamily && !s.destroyed) s.locked = !allLocked;
            if (!allLocked) mWorld.BossSays(speech::kMattresses);
            Say(allLocked ? "Your safehouses are open again" : "To the mattresses: your safehouses are locked");
            LogInfo("safehouse: %s", allLocked ? "stand down" : "to the mattresses");
            break;
        case 2:
            if (!canContract) break;
            mContractMode = true;
            mTargetMode = false;
            Say("Click the man to put out a contract on");
            break;
        case 3: mWorld.SetAutoAttack(kPlayerFamily, !autoAttack); break;
        }
    }
}

void TacticalMode::UpdateLocks() {
    // nobody but the family's own men (and the police) walks into a locked building: a path through its door ends
    // in front of it
    for (const Business& b : mEconomy.Businesses()) {
        if (!b.locked) continue;
        for (Agent& a : mWorld.Agents()) {
            if (!a.alive || a.removed || a.InVehicle() || a.police || !a.IsMoving()) continue;
            const int family = Economy::FamilyOf(a);
            if (family == b.owner || DistanceXZ(a.position, b.entrance) > 12.f || mEconomy.InsideBusiness(b, a.position)) continue;
            const size_t end = std::min(a.path.size(), a.pathIndex + 6);
            for (size_t i = a.pathIndex; i < end; ++i)
                if (mEconomy.InsideBusiness(b, a.path[i])) {
                    a.path.resize(i);   // he stops at the door
                    break;
                }
        }
    }
}

bool TacticalMode::PutOutContract(Agent& target) {
    // family message 0x31 (0x4f5b03): not on a man of your own, not twice; the money goes at once
    const int family = Economy::FamilyOf(target);
    if (!target.alive || target.removed || target.police || family == kNoFamily || family == kPlayerFamily ||
        mWorld.Relations().Allied(kPlayerFamily, family)) {
        Say("A contract is put out on a man of another family");
        return false;
    }
    if (target.contractBy >= 0) {
        Say("He already has a contract on him");
        return false;
    }
    if (mFamily.money < kContractCost) {
        mWorld.BossSays(speech::kLowOnCash);
        return false;
    }
    mFamily.money -= kContractCost;
    target.contractBy = kPlayerFamily;
    target.contractReward = kContractCost;
    mContractReadyAt = mWorldTime + kContractPause;
    Say(TrF("A contract of %1 is out on %2", {Dollars(kContractCost), Tr(target.name)}));
    LogInfo("contract: on %s (family %d) for $%d", target.name.c_str(), family, kContractCost);
    return true;
}

void TacticalMode::PayBounty(Agent& victim, Agent* killer) {
    // 0x4f6a50: the family whose man killed him gets the bounty - any family but his own
    const int by = killer ? Economy::FamilyOf(*killer) : kNoFamily;
    const int reward = victim.contractReward;
    victim.contractBy = -1;
    victim.contractReward = 0;
    if (by == kNoFamily || by == Economy::FamilyOf(victim) || reward <= 0) return;
    if (Family* f = by == kPlayerFamily ? &mFamily : mFamilySystem.Find(by)) f->money += reward;
    if (by == kPlayerFamily) Say(OriginalFormat(text::kBountyPaid, {std::to_string(reward)}));
    LogInfo("contract: %s killed, family %d gets $%d", victim.name.c_str(), by, reward);
}

// ================================================================================================ favours

void TacticalMode::AppendMinimapMarkers(GameContext& ctx, std::vector<Minimap::Marker>& markers) {
    (void)ctx;
    AppendOwnAlerts(markers);   // T.8: a business of yours attacked
    if (mFavor.state != Favor::State::Waiting) return;
    for (int id : mFavor.targets)   // 0x4989c3: the men to kill are marked for the family that took the favour
        if (const Agent* a = mWorld.FindAgent(id); a && a->alive) markers.push_back({a->position, Minimap::MarkerKind::Favor});
}

void TacticalMode::EndFavor(const char* why) {
    if (Agent* p = mWorld.FindAgent(mFavor.prospectId); p && p->alive && p->team == Team::Civilian) {
        p->stationary = false;   // he goes his way (0x497d70)
        p->path.clear();
    }
    LogInfo("favour: %s", why);
    const float next = mWorldTime + 120.f + mFavorRandom.Range(0, 120);
    mFavor = Favor{};
    mFavor.nextTry = next;
}

void TacticalMode::AcceptFavor() {
    mFavor.dialog = false;
    // 0x4987a5: one or two men (rand & 1) + 1, the nearest of a rival family - Reborn: to your safehouse
    const int count = mFavorRandom.Index(2) + 1;
    std::vector<std::pair<float, int>> rivals;
    for (const Agent& a : mWorld.Agents())
        if (a.alive && !a.removed && a.team == Team::Enemy && HostileToYou(a) && !a.police && !a.InVehicle())
            rivals.push_back({DistanceXZ(a.position, mFavor.door), a.id});
    std::sort(rivals.begin(), rivals.end());
    for (size_t i = 0; i < rivals.size() && (int)i < count; ++i) mFavor.targets.push_back(rivals[i].second);
    if (mFavor.targets.empty()) {
        EndFavor("nobody for the favour");
        return;
    }
    mFavor.state = Favor::State::Waiting;
    mFavor.until = mWorldTime + 160.f;   // 0x4f4de3: 160000 ms
    Say(TrF(mFavor.targets.size() == 1 ? "Kill the marked man within %1 seconds" : "Kill the %2 marked men within %1 seconds",
            {"160", std::to_string(mFavor.targets.size())}));
    LogInfo("favour: accepted, %d to kill", (int)mFavor.targets.size());
}

void TacticalMode::UpdateFavor(GameContext& ctx) {
    Economy* economy = ActiveEconomy();
    Agent* prospect = mFavor.prospectId ? mWorld.FindAgent(mFavor.prospectId) : nullptr;
    if (mFavor.state != Favor::State::None && (!prospect || !prospect->alive)) {
        EndFavor("the man who asked is dead");
        return;
    }
    switch (mFavor.state) {
    case Favor::State::None: {
        // [Test] Favor = seconds: the first request comes then for sure
        const float testAt = ctx.automatedTest ? ctx.scenario.ini.GetFloat("test", "favor", 0.f) : 0.f;
        if (ctx.automatedTest && testAt <= 0) return;   // the other tests run as before
        const bool forced = testAt > 0 && mWorldTime >= testAt && !mFavorTested;
        if (!forced && mWorldTime < mFavor.nextTry) return;
        mFavorTested = mFavorTested || forced;
        mFavor.nextTry = mWorldTime + 60.f;
        if (!forced && !mFavorRandom.Chance(0.35f)) return;
        const Business* home = nullptr;   // your safehouse
        for (const Business& b : economy->Businesses())
            if (!home && b.kind == BusinessKind::Safehouse && b.owner == kPlayerFamily && !b.destroyed) home = &b;
        if (!home) return;
        const Vec3 door = home->entrance;
        // the original's prospect (0x4970b0): a man on a block of your family. Reborn: a man for hire in one of your
        // businesses who has the words for it, else a passer-by near one of them, who is a GUNMAN from now on
        // W.3c: first a free prospect in the street near one of your businesses (0x497282: of the hidden types 0 - 2,
        // GUNMAN, HENCHMAN, BOUNCER); the others are for maps without prospects
        const auto nearYours = [&](const Agent& a) {
            for (const Business& b : economy->Businesses())
                if (Economy::CanHireIn(b, kPlayerFamily) && !b.destroyed && DistanceXZ(a.position, b.entrance) < 40.f) return true;
            return false;
        };
        const auto freeInStreet = [&](const Agent& a) {
            return a.alive && !a.removed && a.team == Team::Civilian && !a.stationary && !a.fleeing && !a.police && !a.busy &&
                   !a.InVehicle() && a.muscleOf < 0 && a.workerOf < 0 && a.collectorOf < 0 && a.family < 0 && !a.targetId &&
                   a.type && !economy->At(a.position);
        };
        Agent* man = nullptr;
        {
            std::vector<Agent*> prospects;
            for (Agent& a : mWorld.Agents())
                if ((a.prospectType == "GUNMAN" || a.prospectType == "HENCHMAN" || a.prospectType == "BOUNCER") &&
                    freeInStreet(a) && a.id != mHireAgent && !HitHirePending(a.id) && nearYours(a))
                    prospects.push_back(&a);
            for (int attempt = 0; attempt < 5 && !man && !prospects.empty(); ++attempt) {   // a way to your door
                const size_t pick = (size_t)mFavorRandom.Index((int)prospects.size());
                if (!mWorld.Nav().FindPath(prospects[pick]->position, door, 40000).empty()) man = prospects[pick];
                else prospects.erase(prospects.begin() + (std::ptrdiff_t)pick);
            }
        }
        for (const Business& b : economy->Businesses()) {
            if (man) break;
            if (!Economy::CanHireIn(b, kPlayerFamily) || b.destroyed) continue;
            for (const Business::Recruit& r : b.recruits)
                if (Agent* a = mWorld.FindAgent(r.agentId); !man && a && a->alive && mWorld.CanSay(*a, speech::kAskFavor)) {
                    man = a;
                    economy->TakeRecruit(a->id);
                }
        }
        if (!man) {
            std::vector<Agent*> passers;
            for (Agent& a : mWorld.Agents()) {
                if (!freeInStreet(a) || ToUpper(a.type->Id()) != "CIVILIAN_MALE" || !nearYours(a) ||
                    mWorld.Nav().FindPath(a.position, door, 40000).empty())   // out on the street, a way to your door
                    continue;
                passers.push_back(&a);
            }
            if (passers.empty()) return;
            Agent* passer = passers[(size_t)mFavorRandom.Index((int)passers.size())];
            const Vec3 at = passer->position;
            const float yaw = passer->yaw;
            mWorld.Remove(*passer);
            man = mWorld.Spawn("GUNMAN", Team::Civilian, at, yaw);
            if (!man) return;
        }
        man->stationary = true;
        mWorld.MoveTo(*man, door, false);
        if (man->path.empty() && DistanceXZ(man->position, door) > 3.f) {   // no way to your door: he stays
            man->stationary = false;
            return;
        }
        mFavor.state = Favor::State::Walking;
        mFavor.prospectId = man->id;
        mFavor.door = door;
        mFavor.until = mWorldTime + 120.f;
        if (!man->prospectType.empty())
            LogInfo("favour: the street prospect %d (a %s to be) walks to your safehouse to ask for a favour", man->id,
                    man->prospectType.c_str());
        else
            LogInfo("favour: a %s walks to your safehouse to ask for a favour", man->type->Id().c_str());
        return;
    }
    case Favor::State::Walking:
        if (DistanceXZ(prospect->position, mFavor.door) < 3.f) {
            // 0x498686 / 0x49876e: at the safehouse he asks the boss (40); 30 s for an answer
            mFavor.state = Favor::State::Asking;
            mFavor.until = mWorldTime + 30.f;
            mFavor.dialog = PlayerInputEnabled();
            prospect->path.clear();
            mWorld.Say(*prospect, speech::kAskFavor, true);
            LogInfo("favour: asked at the safehouse");
        } else if (mWorldTime > mFavor.until) {
            EndFavor("he did not get there");
        } else if (prospect->path.empty() && prospect->speed <= 0.01f) {
            mWorld.MoveTo(*prospect, mFavor.door, false);
        }
        return;
    case Favor::State::Asking:
        if (mWorldTime > mFavor.until) EndFavor("no answer");
        return;
    case Favor::State::Waiting: {
        int left = 0;
        for (int id : mFavor.targets)
            if (const Agent* a = mWorld.FindAgent(id); a && a->alive && !a->removed) ++left;
        if (left == 0) {
            // done: he owes you (86) and joins your gang without pay - W.3c: a prospect as his hidden type (0x497a65)
            if (!prospect->prospectType.empty()) {
                const int before = prospect->id;
                Agent* joined = economy->TakeHired(*prospect);
                if (joined) prospect = joined;
                else prospect->prospectType.clear();   // Reborn: his type is missing from the game files - he joins as he is
                LogInfo("favour: the prospect %d becomes a %s (%d)", before, prospect->type->Id().c_str(), prospect->id);
            }
            const CharacterStats& stats = prospect->type->Stats();
            prospect->team = Team::Player;
            prospect->stationary = false;
            if (!stats.uiName.empty()) prospect->name = stats.uiName;
            HiredBy(*prospect);
            mPlayerIds.push_back(prospect->id);
            mWorld.Say(*prospect, speech::kFavorReturned, true);
            GetAudio().PlaySound(kCollectSound, 0.6f);
            Say(TrF("%1 returns the favour and joins your gang", {Tr(prospect->name)}));
            LogInfo("favour: done, %s joins", prospect->type->Id().c_str());
            const float next = mWorldTime + 180.f;
            mFavor = Favor{};
            mFavor.nextTry = next;
        } else if (mWorldTime > mFavor.until) {
            Say("The favour was not done in time");
            EndFavor("time is up");
        }
        return;
    }
    }
}

void TacticalMode::DrawFavorDialog(GameContext& ctx) {
    if (!mFavor.dialog) return;
    const Agent* prospect = mWorld.FindAgent(mFavor.prospectId);
    if (!prospect || !prospect->alive) {
        mFavor.dialog = false;
        return;
    }
    Ui& ui = ctx.ui;
    // what he will become (his hidden type's name), never the raw type id of the passer-by he is now
    const CharacterType* hireType = World::HireType(*prospect);
    std::string name = HireName(*prospect);
    if (name == ToUpper(name) || name.empty()) name = hireType->Name();   // no UI name: the type id would show
    std::string shown = Tr(name);
    if (shown == name && !shown.empty()) shown[0] = (char)std::tolower((unsigned char)shown[0]);   // English: mid-sentence
    const std::string article = std::string("aeiouAEIOU").find(shown.empty() ? ' ' : shown[0]) != std::string::npos ? "An" : "A";
    // one of five variants by the man's id: stays the same while the dialog is open
    static const char* const kHeads[5] = {"%2 %1 asks for a favour", "%2 %1 wants a word with you", "%2 %1 begs for your help",
                                          "%2 %1 needs a friend", "%2 %1 offers you a deal"};
    static const char* const kBodies[5] = {
        "Kill one or two men of another family for him within %3 s, and he joins your gang for nothing.",
        "He has trouble with another family. Take out one or two of their men within %3 s and he works for you, free of charge.",
        "Do him a good turn: put one or two men of another family in the ground within %3 s. Then he is yours, no pay.",
        "Somebody from another family has crossed him. Settle with one or two of them within %3 s and he joins your gang for free.",
        "A favour for a favour: finish off one or two men of another family within %3 s, and he joins your gang without asking a cent."};
    const size_t variant = (size_t)prospect->id % 5;
    const float w = 460, h = 176, x = (Ui::kCanvasWidth - w) * 0.5f, y = Ui::kCanvasHeight - h - 60;
    mHireRect = {x, y, w, h};
    ui.Panel(x, y, w, h, TrF(kHeads[variant], {shown, article, "160"}));
    const UiFont* font = ui.Font(GetFontTable().Get("NPCDialog", "Texts"));
    ui.TextBox(font, TrF(kBodies[variant], {shown, article, "160"}), x + 18, y + 48, w - 36, {0.92f, 0.92f, 0.9f, 1}, 0.9f, 0.f, 3);
    if (ui.Button("ACCEPT", x + 30, y + h - 58, 180, 40)) {
        AcceptFavor();
        return;
    }
    if (ui.Button("NOT NOW", x + w - 210, y + h - 58, 180, 40)) EndFavor("turned down");
}

void TacticalMode::DrawWeaponShop(GameContext& ctx) {
    std::vector<Business>& businesses = mEconomy.Businesses();
    if (mShopBusiness < 0 || mShopBusiness >= (int)businesses.size()) return;
    // the men it serves, by character type (the window's character list, 0x4078d0)
    std::vector<Agent*> men;
    std::vector<std::pair<std::string, int>> types;   // type id, how many
    for (int id : mShopUnits)
        if (Agent* a = mWorld.FindAgent(id); a && a->alive && a->team == Team::Player) {
            men.push_back(a);
            if (upgrades::Offers(a->type).empty()) continue;
            auto it = std::find_if(types.begin(), types.end(), [&](const auto& t) { return t.first == a->type->Id(); });
            if (it == types.end()) types.push_back({a->type->Id(), 1});
            else ++it->second;
        }
    if (men.empty()) {
        mShopBusiness = -1;
        mShopModels.clear();
        return;
    }
    if (std::none_of(types.begin(), types.end(), [&](const auto& t) { return t.first == mShopType; })) {
        mShopType = types.empty() ? std::string() : types.front().first;
        mShopPage = mShopSelected = 0;
    }
    const CharacterType* type = nullptr;
    for (Agent* a : men)
        if (a->type->Id() == mShopType) type = a->type;
    const std::vector<const WeaponDef*> offers = upgrades::Offers(type);
    // a weapon's price for the shown type: what it costs more than each man's present one (0x407fe0)
    auto priceOf = [&](const WeaponDef& w, int& buyers) {
        int price = 0;
        buyers = 0;
        for (Agent* a : men)
            if (a->type == type && upgrades::CanUpgrade(*a, w)) {
                price += upgrades::Price(*a, w);
                ++buyers;
            }
        return price;
    };
    const int perPage = 3, pages = std::max(1, ((int)offers.size() + perPage - 1) / perPage);
    mShopPage = std::clamp(mShopPage, 0, pages - 1);
    mShopSelected = std::clamp(mShopSelected, 0, std::max(0, (int)offers.size() - 1));

    Ui& ui = ctx.ui;
    // Campaign review 2.5: the original's window "STOCK & ORDERS" (built at 0x406300), in its own pixels at its size
    // next to the HUD (layout box "ShopWindow"): the background (buy_weapons/background.png, 512 x 454) at (2, 21) -
    // the store manager's portrait (160 x 210 at 25, 40) in its top left box, what the dealer delivers to you a minute
    // in the top right box (0x4078d0), your men's types in the box under it, three weapon cards (models 150 x 139 at
    // x 26 / 184 / 343, y 279; the marker 156 x 157 at y 277; the price line at y 413: "Bought" red, else "Price: $"),
    // and the buttons at y 435: leave (lrgbutton, 188 x 28, red edge) on the left, buy and buy & leave (smlbutton,
    // 101 x 28, green edges) on the right. The title (BuyWeapons*Headline, red in a yellow outline) ends at x 472, y -10.
    const HudLayout::CanvasRect box = HudBoxes().ToCanvas(HudBoxes().Box("ShopWindow"));
    HudBoxes().Claim(HudBoxes().Box("ShopWindow"));
    const float k = box.w / 512.f;   // canvas units per pixel of the original window
    const float x = box.x, y = box.y;
    mShopRect = {x, y, box.w, box.h};
    auto px = [&](float v) { return x + v * k; };
    auto py = [&](float v) { return y + v * k; };
    const FontTable& fonts = GetFontTable();
    auto fontOf = [&](const char* key) { return ui.Font(fonts.Get("BuyWeapons", key)); };
    // the original's fonts are pixel sizes; on its screen a font of size n is about 0.87 n high (as the NPC dialog)
    auto scaleOf = [&](const UiFont* font) { return font && font->nominal > 0 ? 0.87f * k : k; };
    const UiFont* headline = fontOf("Headline");
    const UiFont* buttonsFont = fontOf("Buttons");
    const UiFont* pricesFont = fontOf("Prices");
    const UiFont* weaponsFont = fontOf("Weapons");
    const UiFont* deliverFont = fontOf("Deliver");
    const UiFont* countFont = fontOf("TypeCount");
    const UiColor cream{230.f / 255.f, 235.f / 255.f, 200.f / 255.f, 1}, orange{1, 150.f / 255.f, 0, 1};
    const UiColor red{1, 0.1f, 0.05f, 1}, grey{0.5f, 0.5f, 0.5f, 1}, yellow{1, 1, 0, 1};

    ui.Draw(ui.Image(kShopBackground), px(2), py(21), 512 * k, 454 * k, {}, 0, 0, 1, 454.f / 512.f);
    // the title: red letters in a yellow outline
    {
        const std::string title = OriginalText(text::kShopTitle);
        const float s = scaleOf(headline), tx = px(472) - ui.TextWidth(headline, title, s), ty = py(-10);
        const float o = std::max(1.f, 1.5f * k);
        for (const auto& d : {std::pair{-o, 0.f}, {o, 0.f}, {0.f, -o}, {0.f, o}, {-o, -o}, {o, o}, {-o, o}, {o, -o}})
            ui.Text(headline, title, tx + d.first, ty + d.second, yellow, s);
        ui.Text(headline, title, tx, ty, {1, 0, 0, 1}, s);
    }
    // the store manager
    const Business& dealer = businesses[mShopBusiness];
    if (const unsigned portrait = ctx.renderer.PortraitTexture(dealer.storeManagerId)) {
        UiImage image;
        image.texture = portrait;
        const float size = std::min(160.f, 210.f) * k;   // a square render, centred in the 160 x 210 window
        ui.Draw(&image, px(25), py(40) + (210 * k - size) * 0.5f, size, size, {}, 0, 1, 1, 0);
    }
    // what the dealer brings you every minute (0x571cd0; "Deliver: %d / minute"): the three bullets on the left, the
    // medikits, explosives and chemicals on the right - an extortioner gets half, ARMS_DEALER_2 twice as much
    {
        int divisor = 1;
        const bool yours = dealer.GoodsFamily(divisor) == kPlayerFamily;
        const int factor = ToUpper(dealer.frontPart->type) == "ARMS_DEALER_2" ? 2 : 1;
        static const char* const kIcons[6] = {"bullethi", "bulletmid", "bulletlo", "medkit", "timebomb", "cyanide"};
        for (int pool = 0; pool < 6; ++pool) {
            const float ix = px(pool < 3 ? 222.f : 366.f), iy = py(44.f + 38.f * (float)(pool % 3));
            ui.Draw(ui.Image(std::string("data/user_interface/ammobar/") + kIcons[pool] + ".png"), ix, iy, 32 * k, 32 * k);
            const int amount = yours ? factor * goods::kArmsDelivery[pool] / divisor : 0;
            ui.Text(deliverFont, OriginalFormat(text::kDeliverPerMinute, {std::to_string(amount)}), ix + 36 * k, iy + 8 * k, cream,
                    scaleOf(deliverFont));
        }
    }
    // your men here, by type (the window's character list): the type's icon and how many; a click shows its weapons
    float tx = px(222);
    mShopTypeMen.clear();
    for (const auto& [id, count] : types) {
        const CharacterType* t = nullptr;
        const Agent* one = nullptr;
        for (Agent* a : men)
            if (a->type->Id() == id) {
                t = a->type;
                one = a;
            }
        const bool chosen = id == mShopType;
        const float iy = py(184);
        const bool hover = ui.Pressable(tx, iy, 32 * k, 32 * k, !chosen);
        const std::string icon = Hud::CharacterIcon(t);
        const UiColor tint = chosen || hover ? UiColor{} : UiColor{0.7f, 0.7f, 0.7f, 1};
        if (!icon.empty()) {
            ui.Draw(ui.Image(icon), tx, iy, 32 * k, 32 * k, tint);
        } else if (one) {   // (Reborn) no icon for his type (the heroes): one of the men's live portrait
            mShopTypeMen.push_back(one->id);
            if (const unsigned portrait = ctx.renderer.PortraitTexture(one->id)) {
                UiImage image;
                image.texture = portrait;
                ui.Draw(&image, tx, iy, 32 * k, 32 * k, tint, 0, 1, 1, 0);
            }
        }
        if (chosen) {   // white edge, as the selected card
            ui.Rect(tx - k, iy - k, 34 * k, k, {1, 1, 1, 1});
            ui.Rect(tx - k, iy + 32 * k, 34 * k, k, {1, 1, 1, 1});
            ui.Rect(tx - k, iy - k, k, 34 * k, {1, 1, 1, 1});
            ui.Rect(tx + 32 * k, iy - k, k, 34 * k, {1, 1, 1, 1});
        }
        if (count > 1) ui.Text(countFont, "x" + std::to_string(count), tx + 34 * k, iy + 8 * k, cream, scaleOf(countFont));
        if (hover && ui.Clicked()) {
            mShopType = id;
            mShopPage = mShopSelected = 0;
        }
        tx += (count > 1 ? 70.f : 40.f) * k;
        if (tx > px(470)) break;
    }
    if (types.empty()) ui.TextBox(deliverFont, "Nobody here can use the weapons sold here.", px(222), py(184), 270 * k, cream, scaleOf(deliverFont));
    const WeaponDef* selected = offers.empty() ? nullptr : offers[(size_t)mShopSelected];
    int buyers = 0;
    const int price = selected ? priceOf(*selected, buyers) : 0;
    if (selected) {   // (Reborn) the selected weapon's numbers, small under the types
        const std::string stats = selected->magazine > 0
                                      ? TrF("Damage %1   Range %2 m   Magazine %3", {std::to_string((int)selected->damage),
                                                                                  std::to_string((int)selected->range), std::to_string(selected->magazine)})
                                      : TrF("Damage %1   close combat", {std::to_string((int)selected->damage)});
        ui.Text(deliverFont, stats, px(222), py(228), grey, scaleOf(deliverFont) * 0.85f);
    }

    // the three cards of this page: the weapon's model (milestone G.5), its name in orange, the price line
    mShopModels.assign(perPage, std::string());
    mShopCardSelected = mShopSelected - mShopPage * perPage;
    static const float kCardX[3] = {26, 184, 343};
    for (int i = 0; i < perPage; ++i) {
        const int index = mShopPage * perPage + i;
        if (index >= (int)offers.size()) break;
        const float cx = px(kCardX[i]), cy = py(277), cw = 154 * k, ch = 154 * k;
        const bool hover = ui.Pressable(cx, cy, cw, ch);
        const WeaponDef& offer = *offers[(size_t)index];
        mShopModels[(size_t)i] = !offer.displayModel.empty() ? offer.displayModel : offer.model;
        if (const unsigned picture = ctx.renderer.ModelViewTexture(kShopViewKey + i); picture && !mShopModels[(size_t)i].empty()) {
            UiImage image;
            image.texture = picture;
            const float size = 118 * k;   // between the name and the price line; a render target is upside down
            ui.Draw(&image, cx + (cw - size) * 0.5f, py(296), size, size, {}, 0, 1, 1, 0);
        }
        if (index == mShopSelected || hover)
            ui.Draw(ui.Image(kShopMarker), cx, cy, 156 * k, 157 * k, index == mShopSelected ? UiColor{} : UiColor{1, 1, 1, 0.4f}, 0, 0,
                    156.f / 256.f, 157.f / 256.f);
        ui.TextCentered(weaponsFont, offer.name, cx + cw * 0.5f, py(282), orange, scaleOf(weaponsFont));
        int n = 0;
        const int p = priceOf(offer, n);
        ui.TextCentered(pricesFont, n > 0 ? OriginalFormat(text::kShopPrice, {std::to_string(p)}) : OriginalText(text::kShopBought),
                        cx + cw * 0.5f, py(415), n > 0 ? (p > mFamily.money ? grey : cream) : red, scaleOf(pricesFont));
        if (hover && ui.Clicked()) mShopSelected = index;
    }

    // the buttons; (Reborn) < > between them when the type has more than three weapons
    auto button = [&](const std::string& label, const char* art, float bx, float bw, UiColor edge, bool enabled) {
        const float bxx = px(bx), byy = py(435), bww = bw * k, bhh = 28 * k;
        const bool hover = ui.Pressable(bxx, byy, bww, bhh, enabled);
        ui.Draw(ui.Image(std::string("data/user_interface/buy_weapons/") + art), bxx, byy, bww, bhh,
                {edge.r, edge.g, edge.b, enabled ? (hover ? 1.f : 0.85f) : 0.4f}, 0, 0, bw / (bw > 120 ? 256.f : 128.f), 28.f / 32.f);
        ui.TextCentered(buttonsFont, label, bxx + bww * 0.5f, byy + 4 * k, enabled ? (hover ? UiColor{1, 1, 1, 1} : cream) : grey,
                        scaleOf(buttonsFont));
        return hover && ui.Clicked();
    };
    if (pages > 1) {
        if (button("<", "smlbutton.png", 218, 28, {0.6f, 0.85f, 1, 1}, mShopPage > 0)) --mShopPage;
        if (button(">", "smlbutton.png", 248, 28, {0.6f, 0.85f, 1, 1}, mShopPage + 1 < pages)) ++mShopPage;
    }
    const bool canBuy = selected && buyers > 0 && mFamily.money >= price;
    bool close = button(OriginalText(text::kShopLeave), "lrgbutton.png", 25, 188, {1, 0, 0, 1}, true);
    const bool buyAndLeave = button(OriginalText(text::kShopBuyAndExit), "smlbutton.png", 386, 101, {0, 1, 0, 1}, canBuy);
    if (button(OriginalText(text::kShopBuy), "smlbutton.png", 279, 101, {0, 1, 0, 1}, canBuy) || buyAndLeave) {
        // every man of the type who can take it gets it (0x408490), each paying the difference
        for (Agent* a : men)
            if (a->type == type && upgrades::CanUpgrade(*a, *selected)) {
                mFamily.money -= upgrades::Price(*a, *selected);
                mWorld.GiveWeapon(*a, selected->id);
                mWorld.Say(*a, speech::kNewWeapon);   // every man rolls (0x4cb450: 34, 0.2); one is heard at a time
            }
        GetAudio().PlaySound(kCollectSound, 0.6f);
        LogInfo("shop: %d x %s bought %s for $%d", buyers, mShopType.c_str(), selected->id.c_str(), price);
        Say(TrF(buyers == 1 ? "%1 man takes the %2" : "%1 men take the %2", {std::to_string(buyers), Tr(selected->name)}));
        close = close || buyAndLeave;
    }
    if (close) {
        mShopBusiness = -1;
        mShopModels.clear();
    }
}

}  // namespace reborn
