// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/economy/price_rules.h - A game's price levels (milestone U.5, the sandbox's "Rivals and economy")
// =====================================================================================================
//  The original has one price for everything; the SANDBOX (game/campaign/sandbox.h) can scale what a business
//  earns, what hiring a man costs and what the arms dealers ask. A game mode sets the rules when it starts (1 each
//  outside the sandbox); the economy, the hire dialog, the computer families and the weapon shop read them.
// =====================================================================================================
#pragma once

#include <algorithm>
#include <cmath>

namespace reborn {

struct PriceRules {
    float income = 1.f;    // x every business's takings (Economy::Credit)
    float men = 1.f;       // x a man's RecruitCost
    float weapons = 1.f;   // x a weapon's price (game/characters/weapon_upgrades.h)

    int Hire(int recruitCost) const { return recruitCost <= 0 ? recruitCost : std::max(1, (int)std::lround(recruitCost * men)); }
    int Weapon(int price) const { return price <= 0 ? price : std::max(1, (int)std::lround(price * weapons)); }
    int Income(int amount) const { return amount <= 0 ? amount : std::max(1, (int)std::lround(amount * income)); }
};

/// The running game's rules.
inline PriceRules& GamePrices() {
    static PriceRules rules;
    return rules;
}

}  // namespace reborn
