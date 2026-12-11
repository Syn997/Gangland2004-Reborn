// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  game/economy/goods.h - The original's goods ("resources", milestone 9b)
// =====================================================================================================
//  Reverse engineered from gangland.exe:
//
//  Types (FUN_00507340 name -> number, FUN_00507410 back): FOOD 1, LIQUOR 3, JEWELLERY 4, STOLEN_GOODS 5,
//  VEHICLE_PARTS 6, ANTIQUES 7, INFORMATION 8, CLOTHING 9 (2 is not used, unknown names count as liquor).
//  Units (FUN_00507480, Lua getresourceunitdescription): PACKETS of food, GALLONS of liquor, PIECES of the rest.
//
//  The stock (Family+0x3C, a list of 10 numbers): add 0x507840, take 0x507810 (only if there is enough),
//  has 0x507860, get 0x507880. Lua: family.getresourceamount / useresource / getliquor / addliquor / useliquor.
//
//  Which goods a map has (0x507890 at the start): the types some business of the map produces (front or back
//  part). The resource bar (0x476700) shows only those, with the icons of data/user_interface/resourcebar and
//  a tooltip each (texts below). [Logic] NoStoreManagers = 1 in the map's ini hides the bar.
//
//  Production (business update 0x572370 -> 0x5722d0, every 3000 ms; customers 0x48f440 -> vtable +0x34):
//      Production = (Type=LIQUOR, Base=2, Worker=4, CivDependent=0)
//      CivDependent = 0   every 3 s  Base + Worker x the business's workers
//      CivDependent = 1   Base for every round a customer pays in that part (hotels, pawn shop, boutique)
//  to the owner, or half of it (integer division by 2) to the extortioner when nobody owns the business.
//
//  Workers (0x5776e0, 0x579200, World::RecruitWorker 0x5bb4d0): a business the family owns or extorts calls
//  prospects - civilians walking the streets - and turns them into its worker type: the distillery DISTILLER
//  (0x3b), the brothels PROSTITUTE (0x40), the loan shark LOANSHARK (0x3e). As many as the building has work
//  places (the list the building loader 0x573040 fills, its size at +0x10).
//
//  Liquor (speak-easies and gambling dens, vtable +0x2c = 0x572970; function bar 0x428b20, message 0x70):
//  the owner switches "[F4] Toggle whether liquor is used or not in the speak-easy" (off at the start). While
//  it is on, a customer in the back part pays double if the owner can take 4 liquor from the stock.
//
//  Theft (thief 0x4a46f0): a THIEF inside a business of another family for 15 s takes StealPercentageN % of
//  that family's liquor and of each ammunition pool ("You stole %d liquer", "You stole a total of %d
//  ammunition", "Nothing to steal!").
//
//  Not used by the original in single player: FoodUpkeep / LiquorCost of the characters and LiquorUsage of the
//  business files are not read by gangland.exe. Spare parts repair vehicles (0x4d4280; Reborn has no garage
//  repairs). The AI families buy specialists with goods (data/text/icmsimulator, milestone 9.4).
// =====================================================================================================
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace reborn {

namespace goods {

inline constexpr int kTypes = 10;   // the stock's size; 1..9 are used
inline constexpr int kFood = 1, kLiquor = 3, kJewellery = 4, kStolenGoods = 5, kVehicleParts = 6, kAntiques = 7,
                     kInformation = 8, kClothing = 9;

/// FUN_00507340: "LIQUOR" -> 3 ... (case does not matter); 0 for an empty name, liquor for unknown ones.
int Parse(const std::string& name);
/// FUN_00507410: 3 -> "LIQUOR".
const char* Name(int type);
/// FUN_00507480: "PACKETS", "GALLONS" or "PIECES".
const char* Unit(int type);
/// Reborn's short name for panels ("liquor", "spare parts"; translated with Tr).
const char* DisplayName(int type);
/// The resource bar's icon (data/user_interface/resourcebar/<icon>.png), empty for an unused type.
const char* Icon(int type);
/// The address of the icon's tooltip in gangland.exe (core/original_text.h), 0 if none.
uint32_t TooltipText(int type);
/// True for the types 1..9 that exist.
bool Valid(int type);

/// The worker type a business part hires (0x57bae0 / 0x57bdb0 / 0x57cba0), empty if none.
std::string WorkerType(const std::string& businessType);
/// Speak-easies and gambling dens: the parts that can serve liquor (the 0x572860 classes).
bool ServesLiquor(const std::string& businessType);

// --- the original's numbers
inline constexpr float kProductionSeconds = 3.f;   // 3000 ms
inline constexpr int kLiquorPerRound = 4;           // taken for a doubled payment (0x572970)
inline constexpr float kStealSeconds = 15.f;        // 0x3a98 ms inside before the thief takes his share
inline constexpr float kDeliverySeconds = 60.f;     // the arms dealer's deliveries (0x571cd0)
/// What an arms dealer delivers every minute to its owner, by ammunition pool (0x694834; half to an
/// extortioner, double from ARMS_DEALER_2).
inline constexpr int kArmsDelivery[6] = {115, 38, 8, 9, 2, 25};

}  // namespace goods

}  // namespace reborn
