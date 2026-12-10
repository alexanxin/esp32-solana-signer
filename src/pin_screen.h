#pragma once
// The PIN screen's look: title, a field that shows one dot per character typed, a hint line,
// and a keyboard with four layers you flip between:
//
//   123   the ten digits (shuffled each time the screen opens) and common symbols
//   #+=   the rest of the symbols
//   abc   lowercase letters, a to z like the restore keyboard
//   ABC   the same in capitals (the arrow key toggles)
//
// It opens on 123, so an old digits-only PIN is typed exactly as before.
// No Arduino code in here: the host simulator draws this same screen on a computer.
#include <lvgl.h>
#include <stddef.h>
#include <stdint.h>

// What a key press hands back: a character 0x20..0x7E, or one of these.
constexpr int kPinKeyBack = -1;
constexpr int kPinKeyOk = -2;
typedef void (*PinKeyFn)(int key);

// Builds the screen on `scr`. `digitOrder` is 0..9 in the order the digit keys show them.
void pinScreenBuild(lv_obj_t* scr, const char* title, const char* hint, lv_color_t hintColor,
                    const uint8_t digitOrder[10], PinKeyFn onKey);

// What is typed so far. The field shows one dot per character, or the characters themselves
// while the eye button is on (small keys make typos easy, so you can check). `typed` must
// stay valid while the screen is up: the eye button redraws from it.
void pinScreenShowTyped(const char* typed);

void pinScreenSetHint(const char* s, lv_color_t color);

// Call when the screen is deleted, so nothing points at its objects any more.
void pinScreenForget();
