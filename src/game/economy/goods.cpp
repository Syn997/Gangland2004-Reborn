// SPDX-License-Identifier: GPL-3.0-or-later
// game/economy/goods.cpp - see goods.h
#include "game/economy/goods.h"

#include "core/strings.h"

namespace reborn::goods {

int Parse(const std::string& name) {
    const std::string n = ToUpper(Trim(name));
    if (n.empty()) return 0;
    if (n == "FOOD") return kFood;
    if (n == "JEWELLERY") return kJewellery;
    if (n == "STOLEN_GOODS") return kStolenGoods;
    if (n == "VEHICLE_PARTS") return kVehicleParts;
    if (n == "ANTIQUES") return kAntiques;
    if (n == "INFORMATION") return kInformation;
    if (n == "CLOTHING") return kClothing;
    return kLiquor;
}

const char* Name(int type) {
    switch (type) {
    case kFood: return "FOOD";
    case kJewellery: return "JEWELLERY";
    case kStolenGoods: return "STOLEN_GOODS";
    case kVehicleParts: return "VEHICLE_PARTS";
    case kAntiques: return "ANTIQUES";
    case kInformation: return "INFORMATION";
    case kClothing: return "CLOTHING";
    default: return "LIQUOR";
    }
}

const char* Unit(int type) {
    if (type == kFood) return "PACKETS";
    if (type >= kJewellery && type <= kClothing) return "PIECES";
    return "GALLONS";
}

const char* DisplayName(int type) {
    switch (type) {
    case kFood: return "food";
    case kJewellery: return "jewellery";
    case kStolenGoods: return "stolen goods";
    case kVehicleParts: return "spare parts";
    case kAntiques: return "antiques";
    case kInformation: return "information";
    case kClothing: return "clothes";
    default: return "liquor";
    }
}

const char* Icon(int type) {
    switch (type) {
    case kFood: return "q_food";
    case kLiquor: return "liquor";
    case kJewellery: return "jewellery";
    case kStolenGoods: return "stolen_goods";
    case kVehicleParts: return "spare_parts";
    case kAntiques: return "antiques";
    case kInformation: return "information";
    case kClothing: return "exp_cloth";
    default: return "";
    }
}

uint32_t TooltipText(int type) {
    // the resource bar's tooltips (0x476700)
    switch (type) {
    case kFood: return 0x688a2c;
    case kLiquor: return 0x6889f4;
    case kJewellery: return 0x6889bc;
    case kStolenGoods: return 0x688980;
    case kVehicleParts: return 0x68893c;
    case kAntiques: return 0x688904;
    case kInformation: return 0x6888c0;
    case kClothing: return 0x688878;
    default: return 0;
    }
}

bool Valid(int type) { return type >= 1 && type < kTypes && type != 2; }

std::string WorkerType(const std::string& businessType) {
    const std::string t = ToUpper(businessType);
    if (t == "DISTILLERY") return "DISTILLER";
    if (t == "BROTHEL_EXCLUSIVE" || t == "BROTHEL_WORN_DOWN") return "PROSTITUTE";
    if (t == "LOAN_SHARK") return "LOANSHARK";
    return "";
}

bool ServesLiquor(const std::string& businessType) {
    const std::string t = ToUpper(businessType);
    return StartsWith(t, "SPEAK_EASY") || StartsWith(t, "GAMBLING_DEN");
}

}  // namespace reborn::goods
