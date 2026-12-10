#include "pin_screen.h"

#include <stdio.h>
#include <string.h>

#include "ui_kit.h"

namespace {

// The keyboard's button lists, row by row ("\n" starts a row, "" ends the list). LVGL keeps
// a pointer to the list it is shown, so every list lives forever: static, never on the stack.
#define SHIFT LV_SYMBOL_UP
#define BACK LV_SYMBOL_BACKSPACE

const char* const kLower[] = {"a", "b", "c", "d", "e", "f", "g", "\n",
                              "h", "i", "j", "k", "l", "m", "n", "\n",
                              "o", "p", "q", "r", "s", "t", "u", "\n",
                              SHIFT, "v", "w", "x", "y", "z", BACK, "\n",
                              "123", "space", "OK", ""};
const char* const kUpper[] = {"A", "B", "C", "D", "E", "F", "G", "\n",
                              "H", "I", "J", "K", "L", "M", "N", "\n",
                              "O", "P", "Q", "R", "S", "T", "U", "\n",
                              SHIFT, "V", "W", "X", "Y", "Z", BACK, "\n",
                              "123", "space", "OK", ""};
const char* const kSymbols[] = {"[", "]", "{", "}", "#", "%", "^", "\n",
                                "*", "+", "=", "\\", "|", "~", "`", "\n",
                                "<", ">", "-", "/", ":", ";", "@", "\n",
                                "123", ".", ",", "?", "!", "_", BACK, "\n",
                                "abc", "space", "OK", ""};
// The digit layer is filled in when the screen opens (the digits move each time).
char gDigitText[10][2];
const char* gDigits[] = {"", "", "", "", "", "", "", "\n",
                         "", "", "", "-", "/", ":", ";", "\n",
                         "(", ")", "$", "&", "@", "\"", "'", "\n",
                         "#+=", ".", ",", "?", "!", "_", BACK, "\n",
                         "abc", "space", "OK", ""};
const int kDigitSlot[10] = {0, 1, 2, 3, 4, 5, 6, 8, 9, 10};  // indexes in gDigits

// Button numbers (LVGL counts buttons, not the "\n"s): row 4 is 21..27, row 5 is 28..30.
constexpr int kShiftButton = 21;
constexpr int kOkButton = 30;

enum Layer { kLayerDigits, kLayerSymbols, kLayerLower, kLayerUpper };

lv_obj_t* gKeys = nullptr;
lv_obj_t* gDots = nullptr;
lv_obj_t* gCount = nullptr;
lv_obj_t* gHint = nullptr;
lv_obj_t* gEye = nullptr;
PinKeyFn gOnKey = nullptr;
const char* gTyped = "";  // the caller's buffer
bool gReveal = false;     // eye on: show the characters instead of dots

void drawField();

void onEye(lv_event_t* e) {
  (void)e;
  gReveal = !gReveal;
  drawField();
}

void setLayer(Layer layer) {
  const char* const* maps[] = {gDigits, kSymbols, kLower, kUpper};
  lv_buttonmatrix_set_map(gKeys, maps[layer]);
  // Bottom row: switch key and OK are 2 wide, space 3 (the other rows are 7 equal keys).
  lv_buttonmatrix_set_button_width(gKeys, 28, 2);
  lv_buttonmatrix_set_button_width(gKeys, 29, 3);
  lv_buttonmatrix_set_button_width(gKeys, 30, 2);
  lv_buttonmatrix_set_button_ctrl(gKeys, kOkButton, LV_BUTTONMATRIX_CTRL_CHECKED);  // lime
  // Every layer has 31 keys, and LVGL keeps a key's settings when the list keeps its size,
  // so the lit shift key must be switched off by hand on the other layers.
  if (layer == kLayerUpper) {
    lv_buttonmatrix_set_button_ctrl(gKeys, kShiftButton, LV_BUTTONMATRIX_CTRL_CHECKED);
  } else {
    lv_buttonmatrix_clear_button_ctrl(gKeys, kShiftButton, LV_BUTTONMATRIX_CTRL_CHECKED);
  }
}

Layer gLayer = kLayerDigits;

void onKeys(lv_event_t* e) {
  uint32_t id = lv_buttonmatrix_get_selected_button(gKeys);
  if (id == LV_BUTTONMATRIX_BUTTON_NONE) return;
  const char* t = lv_buttonmatrix_get_button_text(gKeys, id);
  (void)e;

  // Keys that flip the layer never reach the PIN.
  if (strcmp(t, "123") == 0) gLayer = kLayerDigits;
  else if (strcmp(t, "#+=") == 0) gLayer = kLayerSymbols;
  else if (strcmp(t, "abc") == 0) gLayer = kLayerLower;
  else if (strcmp(t, SHIFT) == 0) gLayer = gLayer == kLayerUpper ? kLayerLower : kLayerUpper;
  else {
    int key;
    if (strcmp(t, BACK) == 0) key = kPinKeyBack;
    else if (strcmp(t, "OK") == 0) key = kPinKeyOk;
    else if (strcmp(t, "space") == 0) key = ' ';
    else key = (unsigned char)t[0];  // every other key is one character
    if (gOnKey != nullptr) gOnKey(key);
    return;
  }
  setLayer(gLayer);
}

}  // namespace

void pinScreenBuild(lv_obj_t* scr, const char* title, const char* hint, lv_color_t hintColor,
                    const uint8_t digitOrder[10], PinKeyFn onKey) {
  gOnKey = onKey;

  lv_obj_t* t = text(scr, title, &inter_16_semibold, kText, 0, 0);
  lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 18);

  // The field: dots (or the characters, eye on), the count, and the eye button.
  lv_obj_t* field = box(scr, 16, 44, 208, 34, kCard, 8);
  gDots = text(field, "", &inter_16_semibold, kLime, 0, 0);
  lv_obj_align(gDots, LV_ALIGN_LEFT_MID, 10, 0);
  gCount = text(field, "", &inter_12, kMuted, 0, 0);
  lv_obj_align(gCount, LV_ALIGN_RIGHT_MID, -44, 0);
  gEye = lv_button_create(field);
  lv_obj_set_size(gEye, 40, 34);
  lv_obj_align(gEye, LV_ALIGN_RIGHT_MID, 0, 0);
  lv_obj_set_style_bg_opa(gEye, LV_OPA_TRANSP, 0);
  lv_obj_set_style_shadow_width(gEye, 0, 0);
  lv_obj_set_style_pad_all(gEye, 0, 0);
  lv_obj_center(text(gEye, LV_SYMBOL_EYE_OPEN, &inter_16_semibold, kMuted, 0, 0));
  lv_obj_add_event_cb(gEye, onEye, LV_EVENT_CLICKED, nullptr);
  gReveal = false;

  gHint = text(scr, hint, &inter_12, hintColor, 0, 0, 216);
  lv_obj_set_style_text_align(gHint, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(gHint, LV_ALIGN_TOP_MID, 0, 84);

  for (int i = 0; i < 10; i++) {
    gDigitText[i][0] = (char)('0' + digitOrder[i]);
    gDigitText[i][1] = '\0';
    gDigits[kDigitSlot[i]] = gDigitText[i];
  }

  gKeys = lv_buttonmatrix_create(scr);
  lv_obj_set_pos(gKeys, 0, 118);
  lv_obj_set_size(gKeys, kScreenW, kScreenH - 118);
  lv_obj_set_style_bg_opa(gKeys, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(gKeys, 0, 0);
  lv_obj_set_style_pad_all(gKeys, 4, 0);
  lv_obj_set_style_pad_gap(gKeys, 4, 0);
  lv_obj_set_style_bg_color(gKeys, kCard, LV_PART_ITEMS);
  lv_obj_set_style_text_color(gKeys, kText, LV_PART_ITEMS);
  lv_obj_set_style_text_font(gKeys, &inter_16_semibold, LV_PART_ITEMS);
  lv_obj_set_style_radius(gKeys, 6, LV_PART_ITEMS);
  lv_obj_set_style_shadow_width(gKeys, 0, LV_PART_ITEMS);
  lv_obj_set_style_border_width(gKeys, 0, LV_PART_ITEMS);
  lv_obj_set_style_bg_color(gKeys, kLime, LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_text_color(gKeys, kGround, LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(gKeys, kLime, LV_PART_ITEMS | LV_STATE_PRESSED);
  lv_obj_set_style_text_color(gKeys, kGround, LV_PART_ITEMS | LV_STATE_PRESSED);
  lv_obj_add_event_cb(gKeys, onKeys, LV_EVENT_VALUE_CHANGED, nullptr);
  gLayer = kLayerDigits;
  setLayer(gLayer);
  pinScreenShowTyped("");
}

void pinScreenShowTyped(const char* typed) {
  gTyped = typed;
  drawField();
}

namespace {
void drawField() {
  if (gDots == nullptr) return;
  size_t count = strlen(gTyped);
  constexpr size_t kFits = 14;  // characters (or dots) that fit left of the count
  char shown[kFits * 2 + 4];
  if (gReveal) {
    // The end of what you typed, where a typo just happened; "..." if the start is cut off.
    if (count <= kFits) snprintf(shown, sizeof shown, "%s", gTyped);
    else snprintf(shown, sizeof shown, "\xE2\x80\xA6%s", gTyped + count - (kFits - 1));
  } else {
    size_t n = count < kFits ? count : kFits;
    for (size_t i = 0; i < n; i++) memcpy(shown + i * 2, "\xC2\xB7", 2);  // middle dot
    shown[n * 2] = '\0';
  }
  lv_label_set_text(gDots, shown);
  lv_obj_set_style_text_color(gDots, gReveal ? kText : kLime, 0);
  lv_obj_set_style_text_letter_space(gDots, gReveal ? 0 : 3, 0);
  lv_obj_set_style_text_font(gDots, gReveal ? &inter_16_semibold : &inter_28_bold, 0);
  lv_obj_align(gDots, LV_ALIGN_LEFT_MID, 10, gReveal ? 0 : -3);  // big dots sit high
  lv_label_set_text(lv_obj_get_child(gEye, 0), gReveal ? LV_SYMBOL_EYE_CLOSE : LV_SYMBOL_EYE_OPEN);
  char c[8] = "";
  if (count > 0) snprintf(c, sizeof c, "%u", (unsigned)count);
  lv_label_set_text(gCount, c);
}
}  // namespace

void pinScreenSetHint(const char* s, lv_color_t color) {
  if (gHint == nullptr) return;
  lv_label_set_text(gHint, s);
  lv_obj_set_style_text_color(gHint, color, 0);
}

void pinScreenForget() {
  gKeys = gDots = gCount = gHint = gEye = nullptr;
  gOnKey = nullptr;
  gTyped = "";
  gReveal = false;
}
