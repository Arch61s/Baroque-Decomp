#pragma once
// PORT: keyboard and gamepad button prompts. Not part of the original game.
//
// While keyboard / mouse is the last-used input device (platform::lastInputGamepad() == false, the same detector the
// free mouse camera uses), every PS2 button glyph the game draws (FUN_00166eb0 glyph cells of TEX_UI05 / TEX_UI04,
// table 0x491ef0) is presented as a keycap with the PC key bound to that PS2 button in controls.ini
// (game::Renderer2D::drawSprites asks game::keycapLabel). With the gamepad active the original glyph is drawn, unless
// controls.ini [gamepad] prompts (PC SETTINGS > BUTTON PROMPTS) asks for Xbox buttons: then the Xbox button bound to
// that PS2 button is drawn in the keycap style (face buttons as coloured rings with their letter, LB / RB / LT / RT as
// caps). This module installs the provider at static init (Baroque-Native only; targets without it keep the original
// glyphs).
#include "game/render2d.hpp"
#include <string>
namespace baroque::game::ui {
// Short keycap label of a raylib KeyboardKey ("E", "Space", "Shift", "Enter", "F1", ...); "" for 0.
std::string keycapKeyName(int key);
// Short keycap label of a platform::MouseBind code ("LMB", "RMB", "MMB", "Wheel+", ...); "" for MB_NONE.
std::string keycapMouseName(int mouseBind);
// Cap for PS2 pad bit `padBit` (SCE_PAD layout, platform::PadBits 0x1..0x8000) or nullptr when the original glyph
// should be shown (gamepad active with PlayStation prompts, or nothing bound). The pointer stays valid until the next
// call for the same bit.
const PromptCap* keyPromptLabel(int padBit);
// True when the gamepad prompts are Xbox buttons: controls.ini prompts = xbox, or auto with a gamepad whose name says
// Xbox / XInput (raylib GetGamepadName).
bool xboxPromptsActive();
}
