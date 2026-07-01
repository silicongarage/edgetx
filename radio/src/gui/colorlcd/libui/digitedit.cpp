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
#include "fp16.h"

// Cursor positions: -1=hundredths, -2=tenths, -3=ones, -4=tens, -5=hundreds, -6=thousands
// << goes LEFT (more significant): ones→tens→hundreds→thousands (cursorPos--: -3 to -6)
// >> goes RIGHT (less significant): thousands→ones→tenths→hundredths (cursorPos++: -6 to -1)
constexpr int FP16_MAX_DIGITS = 6;

// Lookup tables indexed by cursor position (absolute value of cursorPos)
static const int cursorStepTable[]   = {0, 1, 10, 100, 1000, 10000, 100000};
static const int cursorCharIndex[]   = {0, 7, 6, 4, 3, 2, 1};

static int getCursorStep(int cursorPos)
{
  return cursorStepTable[-cursorPos];
}

static uint32_t getCursorCharIndex(int cursorPos)
{
  return cursorCharIndex[-cursorPos];
}

  class DigitArea : public FormField, public Fp16EditCallback
  {
   friend class DigitEdit;

   public:
    // Get initial cursor position — always start at ones (-3)
   DigitArea(DigitEdit* parent, const rect_t& rect) :
       FormField(parent, rect, etx_textarea_create),
       m_numEdit(parent),
       m_lastValue(-9999999),
       m_cursorPos(-3)  // Explicitly start at ones position
   {
     lv_obj_clear_flag(lvobj, LV_OBJ_FLAG_CLICK_FOCUSABLE);

    if (parent->getTextFlags() & CENTERED)
      etx_obj_add_style(lvobj, styles->text_align_center, LV_PART_MAIN);
    else
      etx_obj_add_style(lvobj, styles->text_align_right, LV_PART_MAIN);

    lv_obj_add_flag(lvobj, LV_OBJ_FLAG_ENCODER_ACCEL);

    setFocusHandler([=](bool focus) {
      if (!focus && editMode) {
        // Notify edited handler (like NumberEdit::onEdited)
        if (m_numEdit && m_numEdit->m_onEdited) {
          m_numEdit->m_onEdited(m_numEdit->m_value);
        }
        // Notify FP16 value changed callback (for real-time label updates)
        if (m_numEdit && m_numEdit->m_onFp16ValueChanged) {
          m_numEdit->m_onFp16ValueChanged();
        }
        // Clear static NumberKeyboard fp16 pointer to prevent dangling reference
        NumberKeyboard::setFp16Field(nullptr);
        setEditMode(false);
        hide();
        lv_obj_clear_state(parent->getLvObj(), LV_STATE_FOCUSED | LV_STATE_EDITED);
        lv_obj_clear_state(lvobj, LV_STATE_EDITED);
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

  // Get character index for digit cursor position via lookup table
  uint32_t getCursorCharIndex()
  {
    return ::getCursorCharIndex(m_cursorPos);
  }

  // Position cursor highlight at the target digit character
  void highlightDigit()
  {
    if (lvobj != nullptr && m_cursorOverlay) {
      lv_textarea_t* ta = (lv_textarea_t*)lvobj;
      const char* txt = lv_label_get_text(ta->label);
      uint32_t txtLen = _lv_txt_get_encoded_length(txt);
      uint32_t charIdx = getCursorCharIndex();

      if (charIdx >= txtLen) {
        charIdx = txtLen - 1;
      }

      lv_point_t letter_pos;
      lv_label_get_letter_pos(ta->label, charIdx, &letter_pos);

      const lv_font_t* font = lv_obj_get_style_text_font(lvobj, LV_PART_MAIN);
      uint32_t letter = _lv_txt_encoded_next(&txt[charIdx], nullptr);
      lv_coord_t char_w = lv_font_get_glyph_width(font, letter ? letter : '0', 0);

      // Get the textarea's absolute position
      lv_area_t taArea;
      lv_obj_get_coords(lvobj, &taArea);

      // Get padding offsets of the textarea
      lv_coord_t pad_left = lv_obj_get_style_pad_left(lvobj, LV_PART_MAIN);
      lv_coord_t pad_top = lv_obj_get_style_pad_top(lvobj, LV_PART_MAIN);

      // Position overlay relative to parent (DigitEdit)
      lv_obj_t* parent = (lv_obj_t*)lv_obj_get_parent(lvobj);
      if (parent) {
        lv_area_t parentArea;
        lv_obj_get_coords(parent, &parentArea);

        // Calculate position relative to parent
        int32_t rel_x = taArea.x1 + pad_left + letter_pos.x - parentArea.x1;
        int32_t rel_y = taArea.y1 + pad_top - parentArea.y1;

        lv_obj_set_pos(m_cursorOverlay, rel_x, rel_y);
      } else {
        lv_obj_set_pos(m_cursorOverlay, taArea.x1 + pad_left + letter_pos.x,
                       taArea.y1 + pad_top);
      }

      lv_obj_set_width(m_cursorOverlay, char_w - 2);
      lv_obj_set_height(m_cursorOverlay, LV_PCT(100));

      // Style: yellow/gold background at 50% opacity
      lv_obj_set_style_bg_color(m_cursorOverlay, lv_color_hex(0xFFCC00), LV_PART_MAIN);
      lv_obj_set_style_bg_opa(m_cursorOverlay, 128, LV_PART_MAIN);

      // Ensure overlay is on top
      lv_obj_move_foreground(m_cursorOverlay);
    }
  }

  void onEvent(event_t event) override
  {
    TRACE_WINDOWS("%s received event 0x%X", getWindowDebugString().c_str(),
                  event);

    if (editMode) {
      int value = m_numEdit->m_value;  // Use internal value, don't re-decode from FP16
      switch (event) {
        case EVT_VIRTUAL_KEY_PLUS: {
          value += getCursorStep(m_cursorPos);
          if (value > m_numEdit->vmax) value = m_numEdit->vmin;
          break;
        }

        case EVT_VIRTUAL_KEY_MINUS:
          value -= getCursorStep(m_cursorPos);
          if (value < m_numEdit->vmin) {
            // For scale (allowSign=false): clamp at 0
            if (!m_numEdit->m_allowSign) {
              value = m_numEdit->vmin;
            } else {
              // For offset: wrap around to max
              int range = m_numEdit->vmax - m_numEdit->vmin;
              value = m_numEdit->vmin + ((value - m_numEdit->vmin) % (range + 1));
            }
          }
          break;

        case EVT_VIRTUAL_KEY_FORWARD:
          if (m_cursorPos < -1) {  // >> moves right: tens→ones→tenths→hundredths
            m_cursorPos++;
            update();
          }
          return;

        case EVT_VIRTUAL_KEY_BACKWARD:
          if (m_cursorPos > -FP16_MAX_DIGITS) {  // << moves left: hundredths→tenths→ones→tens→hundreds→thousands
            m_cursorPos--;
            update();
          }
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

      m_numEdit->m_value = value;  // Update internal value directly (no FP16 re-encode yet)
      lv_label_set_text(m_numEdit->label, m_numEdit->getDisplayVal().c_str());
      update();  // Update textarea display

      // Persist FP16 value to sensor on every change (like NumberEdit does for Ratio)
      if (m_numEdit && m_numEdit->_setValue) {
        m_numEdit->_setValue(value);
      }
      if (m_numEdit && m_numEdit->m_onFp16ValueChanged)
        m_numEdit->m_onFp16ValueChanged();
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

  void update()
  {
    if (lvobj != nullptr) {
      int value = m_numEdit->_getValue();
      if (value != m_lastValue) {
        lv_textarea_set_text(lvobj, m_numEdit->getDisplayVal().c_str());
        m_lastValue = value;
      }
      highlightDigit();
    }
  }

 protected:
  DigitEdit* m_numEdit = nullptr;
  lv_obj_t* m_cursorOverlay = nullptr;
  bool m_lastValueSet = false;
  int m_cursorPos = -3;  // cursor position: -1=hundredths, -2=tenths, -3=ones(start), -4=tens, -5=hundreds, -6=thousands
  int m_lastValue;       // track last displayed value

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

    edit->setChangeHandler([=]() {
        // Persist final value when keyboard closes
        if (_setValue != nullptr) {
            _setValue(m_value);
        }
        if (m_onEdited != nullptr) {
            m_onEdited(m_value);
        }
        update();
    });
    edit->setEditMode(true);
    edit->m_cursorOverlay = lv_obj_create(lv_obj_get_parent(edit->getLvObj()));
    lv_obj_set_size(edit->m_cursorOverlay, 0, LV_PCT(100));
    lv_obj_clear_flag(edit->m_cursorOverlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(edit->m_cursorOverlay, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_move_foreground(edit->m_cursorOverlay);
   }

  // Initialize m_value from FP16 source (only done once at open)
  if (!edit->m_lastValueSet) {
    m_value = _getValue();
    edit->m_lastValueSet = true;
  }
  edit->update();
  edit->show();

   lv_group_focus_obj(edit->getLvObj());

#if defined(HARDWARE_KEYS)
    lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());
    if (indev_type == LV_INDEV_TYPE_POINTER) {
      edit->openKeyboard();
    } else {
      edit->directEdit();
    }
#else
    // Simulator: always open keyboard for pointer input
    edit->openKeyboard();
#endif

  // Set FP16 field AFTER openKeyboard() so open()'s clear doesn't undo it
  NumberKeyboard::setFp16Field(edit);
  lv_obj_add_state(lvobj, LV_STATE_FOCUSED);
}

void DigitEdit::update()
{
  if (edit != nullptr) {
    edit->update();
  } else {
    lv_label_set_text(label, getDisplayVal().c_str());
  }
}

std::string DigitEdit::getDisplayVal()
{
  int value = getEditingValue();
  
  // Handle zero case — always show sign for consistent width
  if (value == 0) {
    return "+0000.00";  // Scale and Offset both show + prefix
  }

  // For scale (allowSign=false), ensure value is always non-negative
  if (!m_allowSign && value < 0) {
    return "+0000.00";
  }

  int sign = '+';
  if (m_allowSign && value < 0) {
    sign = '-';
    value = -value;
  }

  int integerPart = value / 100;
  int decimalPart = abs(value % 100);

  char buf[32];
  snprintf(buf, sizeof(buf), "%c%04d.%02d", sign, integerPart, decimalPart);

  return buf;
}

uint16_t DigitEdit::getFp16Value() const
{
  return float_to_fp16((float)m_value / FP16_INTERNAL_MULTIPLIER);
}

void DigitEdit::setValue(int value)
{
  m_value = value;
  // Encode to FP16 via _setValue (same as NumberEdit pattern)
  if (_setValue != nullptr) {
    _setValue(m_value);
  }
  // Update display
  if (edit != nullptr) {
    edit->update();
  } else {
    lv_label_set_text(label, getDisplayVal().c_str());
  }
}
