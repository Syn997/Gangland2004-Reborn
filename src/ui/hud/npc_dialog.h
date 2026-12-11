// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================================================
//  ui/hud/npc_dialog.h - The original's talk dialog: the boss's jobs, the mission's speakers
// =====================================================================================================
//  The original (gangland.exe TelephoneView, data/user_interface/telephoneview/) shows a 512 x 256 box in
//  the lower middle of the screen, made of two pictures:
//
//      dialogbackgroundnew_bg.png       the slate panel
//      dialogbackgroundnew_windows.png  two windows with a blue rim: left an office backdrop with the speaker's
//                                       live portrait in front of it and his name in the black strip under
//                                       it, right a black window for the text
//
//  and green pill buttons (buttonnew.png, tinted) at the bottom right of the text window: text 0x694e28.
//  Fonts: fonts.ini [NPCDialog] Texts / Buttons.
//
//      NpcDialog dialog;
//      dialog.portraitTexture = renderer.PortraitTexture(boss.id);   // or dialog.portraitImage = "....png"
//      dialog.name = "Vincenzo";
//      dialog.text = Tr(call.text);
//      dialog.buttons = {OriginalText(text::kOnIt)};
//      const int clicked = DrawNpcDialog(hud.Layout(), dialog);      // -1 = none this frame
//
//  The box is a HudLayout box ("NpcDialog", Centre: the original centres the dialog on the screen,
//  gangland.exe 0x442263) so it scales with the rest of the HUD. At most two buttons (the original has two places).
// =====================================================================================================
#pragma once

#include "ui/hud/hud_layout.h"

#include <string>
#include <vector>

namespace reborn {

struct NpcDialog {
    unsigned portraitTexture = 0;   // a rendered portrait (Renderer::PortraitTexture); wins over the picture
    std::string portraitImage;      // a picture (VFS path); empty = none
    std::string name, text;
    std::vector<std::string> buttons;   // the first is the right one, the second the left one
};

/// Draws the dialog (between HudLayout::Begin and the end of the Ui frame); returns the button clicked this frame.
int DrawNpcDialog(HudLayout& layout, const NpcDialog& dialog);

}  // namespace reborn
