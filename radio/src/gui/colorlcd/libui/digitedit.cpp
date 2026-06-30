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
 public:
  // Get initial cursor position — always start at ones (-3)
  DigitArea(DigitEdit* parent, const rect_t& rect) :
      FormField(parent, rect, etx_textarea_create),
      m_numEdit(parent),
      m_lastValue(-9999999),
      m_cursorPos(-3)  // Explicitly start at ones position
  {
    lv_obj_clear_flag(lvobj, LV_OBJ_FLAG_CLICK_FOCUSABLE);

    // Override the pad_textarea theme style's PAD_MEDIUM left padding
    lv_obj_set_style_pad_left(lvobj, PAD_SMALL, LV_PART_MAIN);

    if (parent->getTextFlags() & CENTERED)
      etx_obj_add_style(lvobj, styles->text_align_center, LV_PART_MAIN);
    else
      etx_obj_add_style(lvobj, styles->text_align_right, LV_PART_MAIN);

    lv_obj_add_flag(lvobj, LV_OBJ_FLAG_ENCODER_ACCEL);

    setFocusHandler([=](bool focus) {
      if (!focus && editMode) {
        setEditMode(false);
        hide();
        lv_obj_clear_state(parent->getLvObj(), LV_STATE_FOCUSED);
      }
    });

    // Register custom cursor draw event
    lv_obj_add_event_cb(lvobj, cursor_draw_cb, LV_EVENT_DRAW_POST, this);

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

  // Highlight current digit — set EDITED state on overlay so cursor theme style applies
  void highlightDigit()
  {
    if (lvobj != nullptr) {
      // Ensure lvobj is visible and has no flags blocking cursor
      lv_obj_clear_flag(lvobj, LV_OBJ_FLAG_HIDDEN);
      
      // Set EDITED state on lvobj so cursor theme style applies
      if (!lv_obj_has_state(lvobj, LV_STATE_EDITED)) {
        lv_obj_add_state(lvobj, LV_STATE_EDITED);
      }
      
      // Force cursor shown
      lv_textarea_t* ta = (lv_textarea_t*)lvobj;
      if (ta) {
        ta->cursor.show = 1;
      }
      
      lv_textarea_set_cursor_pos(lvobj, getCursorCharIndex());
    }
  }

  // Custom cursor draw callback — draws a bold underline at the target digit position
  static void cursor_draw_cb(lv_event_t* e)
  {
    DigitArea* edit = static_cast<DigitArea*>(lv_event_get_user_data(e));
    if (!edit || edit->deleted()) return;

    lv_obj_t* ta = lv_event_get_target(e);
    if (!ta) return;

    const char* txt = lv_label_get_text(((lv_textarea_t*)ta)->label);
    uint32_t cur_pos = lv_textarea_get_cursor_pos(ta);
    if (cur_pos >= 8) return;  // Our format is always "+0000.00" (8 chars)

    const lv_font_t* font = lv_obj_get_style_text_font(ta, LV_PART_MAIN);
    if (!font) return;

    // Get the character position in the label
    lv_point_t letter_pos;
    lv_label_get_letter_pos(((lv_textarea_t*)ta)->label, cur_pos, &letter_pos);

    // Calculate character width
    uint32_t letter = _lv_txt_encoded_next(&txt[cur_pos], NULL);
    lv_coord_t char_w = lv_font_get_glyph_width(font, letter ? letter : '0', 0);

    // Get textarea bounds and padding
    lv_coord_t pad_left = lv_obj_get_style_pad_left(ta, LV_PART_MAIN);
    lv_coord_t pad_top = lv_obj_get_style_pad_top(ta, LV_PART_MAIN);
    lv_coord_t ta_h = lv_obj_get_height(ta);

    // Underline position: under the character, near bottom of textarea
    

    // Draw underline
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = lv_color_hex(0x4488FF);  // Bold blue
    dsc.bg_opa = LV_OPA_COVER;
    dsc.radius = 0;

    // Underline rect: under the character, at baseline
    lv_area_t underline;
    underline.x1 = ta->coords.x1 + pad_left + letter_pos.x - char_w / 2;
    underline.y1 = ta->coords.y1 + pad_top + ta_h - 4;  // Near bottom
    underline.x2 = underline.x1 + char_w - 1;
    underline.y2 = underline.y1 + 3;  // Bold: 4px thick line

    lv_draw_ctx_t* draw_ctx = (lv_draw_ctx_t*)lv_event_get_draw_ctx(e);
    lv_draw_rect(draw_ctx, &dsc, &underline);
  }

  void onEvent(event_t event) override
  {
    TRACE_WINDOWS("%s received event 0x%X", getWindowDebugString().c_str(),
                  event);

    if (editMode) {
      int value = m_numEdit->_getValue();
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

      m_numEdit->_setValue(value);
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

  void updateCursor() { }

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
    edit->setChangeHandler([=]() { update(); });
  }
  edit->update();
  edit->show();
  lv_group_focus_obj(edit->getLvObj());
  lv_obj_add_state(edit->getLvObj(), LV_STATE_EDITED);

  // Always set FP16 field so NumberKeyboard buttons work (<<, >>, +, -)
  NumberKeyboard::setFp16Field(edit);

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
  int value = _getValue();
  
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
    value = -value;  // Convert to absolute for display calculation
  }
  
  int integerPart = value / 100;
  int decimalPart = abs(value % 100);

  char buf[32];
  snprintf(buf, sizeof(buf), "%c%04d.%02d", sign, integerPart, decimalPart);

  return buf;
}
