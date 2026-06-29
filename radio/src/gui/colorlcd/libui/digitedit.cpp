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

// Step values for cursor positions (for FP16 mode with DECIMALS=2)
// Cursor: -1=ones (step*100), -2=tenths (step*10), -3=hundredths (step*1)
static int getCursorStep(int cursorPos, int baseStep = 1)
{
  switch (cursorPos) {
    case -1: return baseStep * 100; // ones place
    case -2: return baseStep * 10;  // tenths place
    case -3: return baseStep * 1;   // hundredths place
    default: return baseStep;
  }
}

class DigitArea : public FormField
{
 public:
  DigitArea(DigitEdit* parent, const rect_t& rect) :
      FormField(parent, rect, etx_textarea_create),
      m_numEdit(parent)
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
          if (m_cursorPos > -3) m_cursorPos--;  // move cursor right (toward hundredths)
          return;

        case EVT_VIRTUAL_KEY_BACKWARD:
          if (m_cursorPos < -1) m_cursorPos++;  // move cursor left (toward ones)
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
    }

    FormField::onEvent(event);
  }

  void onClicked() override
  {
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());
    if (indev_type == LV_INDEV_TYPE_POINTER) {
      setEditMode(true);
    } else {
      FormField::onClicked();
      if (!editMode) changeEnd();
    }
  }

  void openKeyboard() { NumberKeyboard::open(this); }
  void directEdit() { FormField::onClicked(); }

  void update()
  {
    if (lvobj != nullptr)
      lv_textarea_set_text(lvobj, m_numEdit->getDisplayVal().c_str());
  }

 protected:
  DigitEdit* m_numEdit = nullptr;
  int m_cursorPos = -1;  // cursor position: -1=ones, -2=tenths, -3=hundredths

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
        edit->onEvent(EVT_ROTARY_LEFT);
        break;
      case LV_KEY_RIGHT:
        edit->onEvent(EVT_ROTARY_RIGHT);
        break;
    }
  }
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

#if defined(HARDWARE_KEYS)
    if (edit != nullptr) {
      edit->show();
    }
#endif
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
  
  // Format as integer with cursor position indicating decimal place
  if (value == 0) {
    return "0";
  }

  std::string result = "";
  
  // Add negative sign if needed (only when allowSign is true)
  bool isNegative = value < 0 && m_allowSign;
  if (isNegative) {
    result += "-";
    value = -value;
  }

  // Format the integer value with decimal point based on cursor position
  char buf[16];
  snprintf(buf, sizeof(buf), "%d", value);
  
  int len = strlen(buf);
  
  // Default cursor position is -1 (ones place), so decimal goes after last digit
  int dotPos = len;  // where to insert decimal point
  
  if (dotPos == 0) {
    // Value is small enough that decimal point goes before all digits
    result += "0";
    result += ".";
    // Pad with zeros to fit the decimal places needed
    int extra = -(-1) - len;  // cursor is -1, so we need at least 1 digit after decimal
    for (int i = 0; i < extra && i < 2; i++) result += "0";
    result += buf;
  } else {
    // Decimal point goes within or after the digits
    for (int i = 0; i < dotPos && i < len; i++) result += buf[i];
    if (dotPos < len) {
      result += ".";
      for (int i = dotPos; i < len; i++) result += buf[i];
    }
  }

  return result;
}
