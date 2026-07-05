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

#include "keyboard_fp16.h"
#include "form.h"
#include "mainwindow.h"
#include "etx_lv_theme.h"
#include "keys.h"

static Fp16EditCallback* _fp16Edit = nullptr;

// Track last processed button to suppress LVGL auto-repeat while button is held
static uint16_t _fp16LastBtn = LV_BTNMATRIX_BTN_NONE;

void Fp16Keyboard::setFp16Field(Fp16EditCallback* edit)
{
  _fp16Edit = edit;
}

void Fp16Keyboard::clearFp16Field()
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

constexpr coord_t FP16_KEYBOARD_HEIGHT = 90;
Fp16Keyboard* Fp16Keyboard::_instance = nullptr;

static const char* const fp16_kb_map[] = {"<<",  "-",   "+",   ">>",  "\n",
                                          "MIN", "DEF", "+/-", "MAX", ""};

#define LV_KB_BTN(width) LV_BTNMATRIX_CTRL_POPOVER | width
#define LV_KB_CTRL(width) LV_KEYBOARD_CTRL_BTN_FLAGS | width

static const lv_btnmatrix_ctrl_t fp16_kb_ctrl_map[] = {
    LV_KB_BTN(4), LV_KB_BTN(4), LV_KB_BTN(4),  LV_KB_BTN(4),
    LV_KB_BTN(4), LV_KB_BTN(4), LV_KB_CTRL(4), LV_KB_BTN(4)};

static void on_key(lv_event_t* e)
{
  lv_obj_t* obj = lv_event_get_target(e);
  Fp16Keyboard* kb = (Fp16Keyboard*)lv_event_get_user_data(e);
  if (!obj || !kb) return;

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

  // Suppress auto-repeat for FP16 editing
  if (btn_id == _fp16LastBtn) return;
  _fp16LastBtn = btn_id;

  const char* txt = lv_btnmatrix_get_btn_text(obj, btn_id);
  if (txt == NULL) return;

  kb->handleEvent(txt);
}

void Fp16Keyboard::handleEvent(const char* btn)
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

void Fp16Keyboard::decLarge()
{
  if (_fp16Edit) _fp16Edit->decLarge();
  else field->onEvent(EVT_VIRTUAL_KEY_BACKWARD);
}

void Fp16Keyboard::decSmall()
{
  if (_fp16Edit) _fp16Edit->decSmall();
  else field->onEvent(EVT_VIRTUAL_KEY_MINUS);
}

void Fp16Keyboard::incSmall()
{
  if (_fp16Edit) _fp16Edit->incSmall();
  else field->onEvent(EVT_VIRTUAL_KEY_PLUS);
}

void Fp16Keyboard::incLarge()
{
  if (_fp16Edit) _fp16Edit->incLarge();
  else field->onEvent(EVT_VIRTUAL_KEY_FORWARD);
}

void Fp16Keyboard::setMIN()
{
  if (_fp16Edit) _fp16Edit->setMIN();
  else field->onEvent(EVT_VIRTUAL_KEY_MIN);
}

void Fp16Keyboard::setMAX()
{
  if (_fp16Edit) _fp16Edit->setMAX();
  else field->onEvent(EVT_VIRTUAL_KEY_MAX);
}

void Fp16Keyboard::setDEF()
{
  if (_fp16Edit) _fp16Edit->setDEF();
  else field->onEvent(EVT_VIRTUAL_KEY_DEFAULT);
}

void Fp16Keyboard::changeSign()
{
  if (_fp16Edit) _fp16Edit->changeSign();
  else field->onEvent(EVT_VIRTUAL_KEY_SIGN);
}

#if defined(HARDWARE_KEYS)

#if (defined(KEYS_GPIO_REG_PAGEUP) || defined(USE_HATS_AS_KEYS)) && \
    !defined(PCBX12S)
// Radios with both PGUP and PGDN buttons except X12S
void Fp16Keyboard::onPressSYS() { decLarge(); }
void Fp16Keyboard::onLongPressSYS() { setMIN(); }
void Fp16Keyboard::onPressMDL() { incLarge(); }
void Fp16Keyboard::onLongPressMDL() { setMAX(); }
void Fp16Keyboard::onPressTELE() { changeSign(); }
void Fp16Keyboard::onLongPressTELE() { setDEF(); }
void Fp16Keyboard::onPressPGUP() { decSmall(); }
void Fp16Keyboard::onPressPGDN() { incSmall(); }
void Fp16Keyboard::onLongPressPGUP() {}
void Fp16Keyboard::onLongPressPGDN() {}
#else
// Radios with only a single PGUP/DN button or X12S
void Fp16Keyboard::onPressSYS() { decSmall(); }
void Fp16Keyboard::onLongPressSYS() { setMIN(); }
void Fp16Keyboard::onPressMDL() { incLarge(); }
void Fp16Keyboard::onLongPressMDL() { changeSign(); }
void Fp16Keyboard::onPressTELE() { incSmall(); }
void Fp16Keyboard::onLongPressTELE() { setMAX(); }
#if defined(PCBX12S)
void Fp16Keyboard::onPressPGUP() { decLarge(); }
#else
void Fp16Keyboard::onPressPGUP() { setDEF(); }
#endif
void Fp16Keyboard::onPressPGDN() { decLarge(); }
void Fp16Keyboard::onLongPressPGUP() { setDEF(); }
void Fp16Keyboard::onLongPressPGDN() { setDEF(); }
#endif

#endif

Fp16Keyboard::Fp16Keyboard() : Keyboard(FP16_KEYBOARD_HEIGHT)
{
  // setup custom keyboard
  lv_keyboard_set_map(keyboard, LV_KEYBOARD_MODE_USER_1,
                      (const char**)fp16_kb_map, fp16_kb_ctrl_map);

  lv_keyboard_set_mode(keyboard, LV_KEYBOARD_MODE_USER_1);
}

Fp16Keyboard::~Fp16Keyboard() { _instance = nullptr; }

void Fp16Keyboard::open(FormField* field)
{
  if (!_instance) _instance = new Fp16Keyboard();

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
