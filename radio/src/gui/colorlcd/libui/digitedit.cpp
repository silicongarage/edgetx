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

#include "digitedit.h"
#include "keyboard_number.h"
#include "etx_lv_theme.h"

// Maximum cursor positions for digit editing: -1=ones, -2=tenths, -3=hundredths, -4=tens, -5=hundreds, -6=thousands
constexpr int FP16_MAX_DIGITS = 6;  // Supports up to 9999.99

// Step values for cursor positions
// Cursor: -1=ones (step*100), -2=tenths (step*10), -3=hundredths (step*1)
//         -4=thousands (step*1000), etc.
static int getCursorStep(int cursorPos, int baseStep = 1)
{
  switch (cursorPos) {
    case -1: return baseStep * 100;   // ones place
    case -2: return baseStep * 10;    // tenths place
    case -3: return baseStep * 1;     // hundredths place
    default: {
      int power = -(cursorPos + 3);  // -4->1000, -5->10000, etc.
      int mult = 1;
      for (int i = 0; i < power; i++) mult *= 10;
      return baseStep * mult;
    }
  }
}

class DigitArea : public FormField, public Fp16EditCallback
{
 public:
  DigitArea(DigitEdit* parent, const rect_t& rect) :
      FormField(parent, rect, etx_textarea_create),
      m_numEdit(parent),
      m_lastValue(-9999999)  // Force initial update
  {
    lv_obj_clear_flag(lvobj, LV_OBJ_FLAG_CLICK_FOCUSABLE);

    if (parent->getTextFlags() & CENTERED)
      etx_obj_add_style(lvobj, styles->text_align_center, LV_PART_MAIN);
    else
      etx_obj_add_style(lvobj, styles->text_align_right, LV_PART_MAIN);

    // Allow encoder acceleration
    lv_obj_add_flag(lvobj, LV_OBJ_FLAG_ENCODER_ACCEL);

    setFocusHandler([=](bool focus) {
      if (!focus && editMode) {
        setEditMode(false);
        hide();
        lv_obj_clear_state(parent->getLvObj(), LV_STATE_FOCUSED);
      }
    });

    lv_obj_add_event_cb(lvobj, digitedit_cb, LV_EVENT_KEY, this);

    update();
  }

#if defined(DEBUG_WINDOWS)
  std::string getName() const override
  {
    if(m_numEdit)
       return "DigitArea(" + m_numEdit->getName() + ")";
    else
       return "DigitArea(unknown)";
  }
#endif

  // Convert digit cursor position to LVGL textarea character index
  // Decimal point is at index 4 (positive) or 5 (negative).
  // All indices are monotonic left-to-right.
  // "0123.45":    -6(0),-5(1),-4(2),-3(3=ones),. (4),-2(5=tenths),-1(6=hundredths)
  // "-0123.45":   -(0),-6(1),-5(2),-4(3=ones),. (4),-3(5=tenths),-2(6=hundredths)
  uint32_t getCursorCharIndex()
  {
    int value = m_numEdit->_getValue();
    bool isNegative = value < 0 && m_numEdit->m_allowSign;

    // Decimal point index: 4 for positive, 5 for negative
    int decimalIdx = isNegative ? 5 : 4;

    // All positions: index = decimalIdx + cursorPos
    // -1 (ones)     -> decimalIdx + (-1) = decimalIdx - 1
    // -2 (tenths)   -> decimalIdx + (-2) = decimalIdx - 2
    // -3 (hundredths)-> decimalIdx + (-3) = decimalIdx - 3
    // -4 (tens)     -> decimalIdx + (-4) = decimalIdx - 4
    // -5 (hundreds) -> decimalIdx + (-5) = decimalIdx - 5
    // -6 (thousands)-> decimalIdx + (-6) = decimalIdx - 6
    return (uint32_t)(decimalIdx + m_cursorPos);
  }

  void onEvent(event_t event) override
  {
    TRACE_WINDOWS("%s received event 0x%X", getWindowDebugString().c_str(),
                  event);

    if (editMode) {
      int value = m_numEdit->_getValue();
      switch (event) {
        case EVT_VIRTUAL_KEY_PLUS:
          value += getCursorStep(m_cursorPos);
          if (value > m_numEdit->vmax) value = m_numEdit->vmax;
          break;

        case EVT_VIRTUAL_KEY_MINUS:
          value -= getCursorStep(m_cursorPos);
          if (value < m_numEdit->vmin) value = m_numEdit->vmin;
          break;

        case EVT_VIRTUAL_KEY_FORWARD:
          if (m_cursorPos > -FP16_MAX_DIGITS) m_cursorPos--;  // move cursor right (toward hundredths)
          updateCursor();
          return;

        case EVT_VIRTUAL_KEY_BACKWARD:
          if (m_cursorPos < -1) m_cursorPos++;  // move cursor left (toward ones)
          updateCursor();
          return;

        case EVT_VIRTUAL_KEY_DEFAULT:
          value = m_numEdit->vdefault;
          break;

        case EVT_VIRTUAL_KEY_MAX:
          value = m_numEdit->vmax;
          break;

        case EVT_VIRTUAL_KEY_MIN:
          value = m_numEdit->vmin;
          break;

        case EVT_VIRTUAL_KEY_SIGN:
          if (m_numEdit->m_allowSign) {
            value = -value;
            if (value < m_numEdit->vmin) value = m_numEdit->vmin;
            if (value > m_numEdit->vmax) value = m_numEdit->vmax;
          }
          break;

        default:
          FormField::onEvent(event);
          return;
      }

      m_numEdit->_setValue(value);
      // Update display immediately after value change
      lv_label_set_text(m_numEdit->label, m_numEdit->getDisplayVal().c_str());
      update();
    }

    FormField::onEvent(event);
  }

  void onClicked() override
  {
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());
    if (indev_type == LV_INDEV_TYPE_POINTER) {
      setEditMode(true);
      lv_obj_add_state(lvobj, LV_STATE_EDITED);
    } else {
      FormField::onClicked();
      if (!editMode) changeEnd();
    }
  }

  void openKeyboard() { NumberKeyboard::open(this); }
  void directEdit() { FormField::onClicked(); }

  // Update only the cursor position without changing text
  void updateCursor()
  {
    if (lvobj != nullptr) {
      lv_textarea_set_cursor_pos(lvobj, getCursorCharIndex());
    }
  }

  void update()
  {
    if (lvobj != nullptr) {
      int value = m_numEdit->_getValue();
      // Only update text if value actually changed (avoids resetting LVGL cursor)
      if (value != m_lastValue) {
        lv_textarea_set_text(lvobj, m_numEdit->getDisplayVal().c_str());
        lv_textarea_set_cursor_pos(lvobj, getCursorCharIndex());
        m_lastValue = value;
      } else {
        // Text unchanged, just reposition cursor
        lv_textarea_set_cursor_pos(lvobj, getCursorCharIndex());
      }
    }
  }

 protected:
  DigitEdit* m_numEdit = nullptr;
  int m_cursorPos = -1;  // cursor position: -1=ones, -2=tenths, -3=hundredths
  int m_lastValue;       // track last displayed value to avoid redundant updates

  void onCancel() override
  {
    onClicked();
  }

  static void digitedit_cb(lv_event_t* e)
  {
    DigitArea* edit = (DigitArea*)lv_event_get_user_data(e);
    if (!edit || edit->deleted()) return;

    uint32_t key = lv_event_get_key(e);
    switch (key) {
      case LV_KEY_LEFT:
        edit->onEvent(EVT_VIRTUAL_KEY_BACKWARD);
        break;
      case LV_KEY_RIGHT:
        edit->onEvent(EVT_VIRTUAL_KEY_FORWARD);
        break;
    }
  }

  // Fp16EditCallback interface implementations for NumberKeyboard
  void decLarge() override { onEvent(EVT_VIRTUAL_KEY_BACKWARD); }
  void decSmall() override { onEvent(EVT_VIRTUAL_KEY_MINUS); }
  void incSmall() override { onEvent(EVT_VIRTUAL_KEY_PLUS); }
  void incLarge() override { onEvent(EVT_VIRTUAL_KEY_FORWARD); }
  void setMIN() override { onEvent(EVT_VIRTUAL_KEY_MIN); }
  void setMAX() override { onEvent(EVT_VIRTUAL_KEY_MAX); }
  void setDEF() override { onEvent(EVT_VIRTUAL_KEY_DEFAULT); }
  void changeSign() override { onEvent(EVT_VIRTUAL_KEY_SIGN); }

};

DigitEdit::DigitEdit(Window* parent, const rect_t& rect, int vmin, int vmax,
                     std::function<int()> getValue,
                     std::function<void(int)> setValue, LcdFlags textFlags) :
    TextButton(parent, rect, "", [=]() { openEdit(); return 0; }),
    _getValue(std::move(getValue)),
    _setValue(std::move(setValue)),
    vmin(vmin),
    vmax(vmax)
{
  if (rect.w == 0 || rect.w == LV_SIZE_CONTENT) setWidth(EdgeTxStyles::EDIT_FLD_WIDTH);

  setTextFlag(textFlags);

  padLeft(PAD_MEDIUM);
  padRight(PAD_SMALL);

  lv_obj_set_width(label, LV_PCT(100));

  if (textFlags & CENTERED)
    etx_obj_add_style(label, styles->text_align_center, LV_PART_MAIN);
  else
    etx_obj_add_style(label, styles->text_align_right, LV_PART_MAIN);

  update();
}

void DigitEdit::openEdit()
{
  if (edit == nullptr) {
    edit = new DigitArea(this, rect);
    edit->setChangeHandler([=]() { update(); });
  }
  edit->update();
  edit->show();
  lv_group_focus_obj(edit->getLvObj());
  lv_obj_add_state(edit->getLvObj(), LV_STATE_EDITED);

#if defined(HARDWARE_KEYS)
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());
    if (indev_type == LV_INDEV_TYPE_POINTER) {
      // Register this edit with NumberKeyboard for FP16 button handling
      NumberKeyboard::setFp16Field(edit);
      edit->openKeyboard();
    } else {
      edit->directEdit();
    }
#endif

  lv_obj_add_state(lvobj, LV_STATE_FOCUSED);
}

void DigitEdit::update()
{
  if (edit != nullptr) {
    edit->update();
  } else {
    // Update the label text when not in edit mode
    lv_label_set_text(label, getDisplayVal().c_str());
  }
}

std::string DigitEdit::getDisplayVal()
{
  int value = _getValue();
  
  // Handle zero case
  if (value == 0) {
    return "0000.00";  // Display with leading zeros for cursor positioning
  }

  // Format as FP16 with decimal point: value=100 -> "0001.00", value=-250 -> "-0002.50"
  std::string result = "";
  
  // Add negative sign if needed (only when allowSign is true)
  bool isNegative = value < 0 && m_allowSign;
  if (isNegative) {
    result += "-";
    value = -value;
  }

  // Format integer with leading zeros and 2 decimal places (FP16_DECIMALS=2)
  // value is stored as "display_value * 100", so divide by 100
  int integerPart = value / 100;
  int decimalPart = value % 100;

  char buf[32];
  if (isNegative) {
    snprintf(buf, sizeof(buf), "-%04d.%02d", integerPart, decimalPart);
  } else {
    snprintf(buf, sizeof(buf), "%04d.%02d", integerPart, decimalPart);
  }

  return buf;
}
