/*
 * Copyright (C) EdgeTX
 *
 * Based on code named
 *   libopenui - https://github.com/opentx/libopenui
 *
 * License GPLv2: http://www.gnu.org/licenses/gpl-2.0.html
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#include "keyboard_number.h"
#include "keyboard_fp16.h"

static Fp16EditCallback* _fp16Edit = nullptr;

// Track last processed button to suppress LVGL auto-repeat while button is held
static uint16_t _fp16LastBtn = LV_BTNMATRIX_BTN_NONE;

void NumberKeyboard::setFp16Field(Fp16EditCallback* edit)
{
  _fp16Edit = edit;
}

void NumberKeyboard::clearFp16Field()
{
  _fp16Edit = nullptr;
}

bool dispatchFp16HardwareEvent(event_t evt)
{
  if (!_fp16Edit) return false;

  if (evt == EVT_KEY_BREAK(KEY_PAGEUP)) {
    _fp16Edit->decLarge();
    return true;
  } else if (evt == EVT_KEY_BREAK(KEY_PAGEDN)) {
    _fp16Edit->incLarge();
    return true;
  }
  return false;
}

#include "numberedit.h"

constexpr coord_t KEYBOARD_HEIGHT = 90;
NumberKeyboard* NumberKeyboard::_instance = nullptr;

static const char* const number_kb_map[] = {"<<",  "-",   "+",   ">>",  "\n",
                                            "MIN", "DEF", "+/-", "MAX", ""};

#define LV_KB_BTN(width) LV_BTNMATRIX_CTRL_POPOVER | width
#define LV_KB_CTRL(width) LV_KEYBOARD_CTRL_BTN_FLAGS | width

static const lv_btnmatrix_ctrl_t number_kb_ctrl_map[] = {
    LV_KB_BTN(4), LV_KB_BTN(4), LV_KB_BTN(4),  LV_KB_BTN(4),
    LV_KB_BTN(4), LV_KB_BTN(4), LV_KB_CTRL(4), LV_KB_BTN(4)};

static void on_key(lv_event_t* e)
{
  lv_obj_t* obj = lv_event_get_target(e);
  NumberKeyboard* edit = (NumberKeyboard*)lv_event_get_user_data(e);
  if (!obj || !edit) return;

  lv_event_code_t code = lv_event_get_code(e);

  // Reset tracking on release so next press is allowed
  if (code == LV_EVENT_RELEASED || code == LV_EVENT_CANCEL) {
    _fp16LastBtn = LV_BTNMATRIX_BTN_NONE;
    return;
  }

  uint16_t btn_id = lv_btnmatrix_get_selected_btn(obj);
  if (btn_id == LV_BTNMATRIX_BTN_NONE) {
    _fp16LastBtn = LV_BTNMATRIX_BTN_NONE;
    return;
  }

  // Suppress auto-repeat only during FP16 editing (Ratio mode retains existing auto-repeat)
  if (_fp16Edit && btn_id == _fp16LastBtn) return;
  if (_fp16Edit) _fp16LastBtn = btn_id;

  const char* txt = lv_btnmatrix_get_btn_text(obj, btn_id);
  if (txt == NULL) return;

  edit->handleEvent(txt);
}

void NumberKeyboard::handleEvent(const char* btn)
{
  if (strcmp(btn, "<<") == 0)
    decLarge();
  else if (strcmp(btn, "-") == 0)
    decSmall();
  else if (strcmp(btn, "+") == 0)
    incSmall();
  else if (strcmp(btn, ">>") == 0)
    incLarge();
  else if (strcmp(btn, "MIN") == 0)
    setMIN();
  else if (strcmp(btn, "DEF") == 0)
    setDEF();
  else if (strcmp(btn, "MAX") == 0)
    setMAX();
  else if (strcmp(btn, "+/-") == 0)
    changeSign();
}

void NumberKeyboard::decLarge()
{
  if (_fp16Edit) { _fp16Edit->decLarge(); }
  else { field->onEvent(EVT_VIRTUAL_KEY_BACKWARD); }
}

void NumberKeyboard::decSmall()
{
  if (_fp16Edit) { _fp16Edit->decSmall(); }
  else { field->onEvent(EVT_VIRTUAL_KEY_MINUS); }
}

void NumberKeyboard::incSmall()
{
  if (_fp16Edit) { _fp16Edit->incSmall(); }
  else { field->onEvent(EVT_VIRTUAL_KEY_PLUS); }
}

void NumberKeyboard::incLarge()
{
  if (_fp16Edit) { _fp16Edit->incLarge(); }
  else { field->onEvent(EVT_VIRTUAL_KEY_FORWARD); }
}

void NumberKeyboard::setMIN()
{
  if (_fp16Edit) { _fp16Edit->setMIN(); }
  else { field->onEvent(EVT_VIRTUAL_KEY_MIN); }
}

void NumberKeyboard::setMAX()
{
  if (_fp16Edit) { _fp16Edit->setMAX(); }
  else { field->onEvent(EVT_VIRTUAL_KEY_MAX); }
}

void NumberKeyboard::setDEF()
{
  if (_fp16Edit) { _fp16Edit->setDEF(); }
  else { field->onEvent(EVT_VIRTUAL_KEY_DEFAULT); }
}

void NumberKeyboard::changeSign()
{
  if (_fp16Edit) { _fp16Edit->changeSign(); }
  else { field->onEvent(EVT_VIRTUAL_KEY_SIGN); }
}

#if defined(HARDWARE_KEYS)

#if (defined(KEYS_GPIO_REG_PAGEUP) || defined(USE_HATS_AS_KEYS)) && \
    !defined(PCBX12S)
// Radios with both PGUP and PGDN buttons except X12S
void NumberKeyboard::onPressSYS() { decLarge(); }
void NumberKeyboard::onLongPressSYS() { setMIN(); }
void NumberKeyboard::onPressMDL() { incLarge(); }
void NumberKeyboard::onLongPressMDL() { setMAX(); }
void NumberKeyboard::onPressTELE() { changeSign(); }
void NumberKeyboard::onLongPressTELE() { setDEF(); }
void NumberKeyboard::onPressPGUP() { decSmall(); }
void NumberKeyboard::onPressPGDN() { incSmall(); }
void NumberKeyboard::onLongPressPGUP() {}
void NumberKeyboard::onLongPressPGDN() {}
#else
// Radios witb only a single PGUP/DN button or X12S
void NumberKeyboard::onPressSYS() { decSmall(); }
void NumberKeyboard::onLongPressSYS() { setMIN(); }
void NumberKeyboard::onPressMDL() { incLarge(); }
void NumberKeyboard::onLongPressMDL() { changeSign(); }
void NumberKeyboard::onPressTELE() { incSmall(); }
void NumberKeyboard::onLongPressTELE() { setMAX(); }
#if defined(PCBX12S)
void NumberKeyboard::onPressPGUP() { decLarge(); }
#else
void NumberKeyboard::onPressPGUP() { setDEF(); }
#endif
void NumberKeyboard::onPressPGDN() { decLarge(); }
void NumberKeyboard::onLongPressPGUP() { setDEF(); }
void NumberKeyboard::onLongPressPGDN() { setDEF(); }
#endif

#endif

NumberKeyboard::NumberKeyboard() : Keyboard(KEYBOARD_HEIGHT)
{
  // setup custom keyboard
  lv_keyboard_set_map(keyboard, LV_KEYBOARD_MODE_USER_1,
                      (const char**)number_kb_map, number_kb_ctrl_map);

  lv_keyboard_set_mode(keyboard, LV_KEYBOARD_MODE_USER_1);
}

NumberKeyboard::~NumberKeyboard() { _instance = nullptr; }

void NumberKeyboard::open(FormField* field)
{
  if (!_instance) _instance = new NumberKeyboard();

  lv_obj_clear_flag(_instance->lvobj, LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(_instance->keyboard, LV_OBJ_FLAG_HIDDEN);

  // If switching between FP16 fields, clean up the old field first
  // hide(false) operates on Keyboard::field (the old field), persists value,
  // fires callbacks, clears states, then setField() re-attaches for the new field
  if (_fp16Edit) {
    Keyboard::hide(false);
  }

  _instance->setField(field);
  clearFp16Field();

  auto kb = _instance->keyboard;
  lv_keyboard_set_textarea(kb, nullptr);

  lv_obj_remove_event_cb(kb, on_key);
  lv_obj_add_event_cb(kb, on_key, LV_EVENT_VALUE_CHANGED, _instance);
  lv_obj_add_event_cb(kb, on_key, LV_EVENT_RELEASED, _instance);
  lv_obj_add_event_cb(kb, on_key, LV_EVENT_CANCEL, _instance);
}
