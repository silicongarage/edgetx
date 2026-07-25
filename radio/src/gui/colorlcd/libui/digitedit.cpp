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
#include "keyboard_fp16.h"
#include "etx_lv_theme.h"
#include "fp16.h"

#ifndef DIGITEDIT_CURSOR_BLINK_TIME
  #define DIGITEDIT_CURSOR_BLINK_TIME 400
#endif

// Cursor positions (negative = digit significance, -1 = least significant)
constexpr int CURSOR_THOUSANDTHS = -1;
constexpr int CURSOR_HUNDREDTHS  = -2;
constexpr int CURSOR_TENTHS      = -3;
constexpr int CURSOR_ONES        = -4;  // Default start position
constexpr int CURSOR_TENS        = -5;
constexpr int CURSOR_HUNDREDS    = -6;
constexpr int FP16_MAX_DIGITS    = 6;   // hundreds→thousandths range

// Display format: +000.000 (3 integer + 3 decimal, 9 chars total)
constexpr int FP16_DECIMAL_PLACES = 3;
constexpr int FP16_INTEGER_DIGITS = 3;

// Cursor styling
constexpr int FP16_CURSOR_BAR_WIDTH = 4;

// Lookup tables indexed by cursor position (absolute value of cursorPos)
static const int cursorStepTable[]   = {0, 1, 10, 100, 1000, 10000, 100000};
static const int cursorCharIndex[]   = {0, 7, 6, 5, 3, 2, 1};

static int getCursorStep(int cursorPos)
{
  return cursorStepTable[-cursorPos];
}

static uint32_t getCursorCharIndex(int cursorPos)
{
  return cursorCharIndex[-cursorPos];
}

/*
 * Recompute cursor area from first principles at draw time.
 * Avoids stale LVGL geometry cache: lv_label_get_letter_pos uses cached
 * content_coords for alignment offsets, which go stale after async hide/show.
 */
static void refreshCursorArea(lv_obj_t* obj)
{
  lv_textarea_t* ta = (lv_textarea_t*)obj;

  uint32_t cur = ta->cursor.pos;
  if(cur == 0) return;

  // Font & line height
  const lv_font_t* font = lv_obj_get_style_text_font(obj, LV_PART_MAIN);
  lv_coord_t letter_h = lv_font_get_line_height(font);

  // Text measurement (cache-independent)
  const char* txt = lv_label_get_text(ta->label);
  uint32_t txtLen = _lv_txt_get_encoded_length(txt);
  if(cur > txtLen) cur = txtLen;

  // Cursor on RIGHT side of character
  lv_coord_t charW = lv_font_get_glyph_width(font, '0', '\0');
  lv_coord_t xRight = lv_txt_get_width(txt, cur, font, 0, LV_TEXT_FLAG_NONE) + charW;

  // Alignment offset: text may not start at x=0 within the label
  lv_obj_update_layout(ta->label);
  lv_coord_t textW = lv_txt_get_width(txt, txtLen, font, 0, LV_TEXT_FLAG_NONE);
  lv_coord_t contentW = lv_obj_get_width(ta->label);
  lv_coord_t alignOff = 0;
  lv_text_align_t align = lv_obj_calculate_style_text_align(ta->label, LV_PART_MAIN, txt);
  if(align == LV_TEXT_ALIGN_CENTER)
    alignOff = (contentW - textW) / 2;
  else if(align == LV_TEXT_ALIGN_RIGHT)
    alignOff = contentW - textW;

  xRight += alignOff;

  // Cursor area from padding & border
  lv_coord_t bw = lv_obj_get_style_border_width(obj, LV_PART_CURSOR);
  lv_coord_t right  = lv_obj_get_style_pad_right(obj, LV_PART_CURSOR) + bw;
  lv_coord_t top    = lv_obj_get_style_pad_top(obj, LV_PART_CURSOR) + bw;
  lv_coord_t bottom = lv_obj_get_style_pad_bottom(obj, LV_PART_CURSOR) + bw;

  uint32_t bytePos = _lv_txt_encoded_get_byte_id(txt, cur);
  ta->cursor.txt_byte_pos = bytePos;
  ta->cursor.area.x1 = xRight - charW;
  ta->cursor.area.y1 = -top;
  ta->cursor.area.x2 = xRight + right - 1;
  ta->cursor.area.y2 = letter_h - 1 + bottom;
}

  class DigitArea : public FormField, public Fp16EditCallback
  {
   friend class DigitEdit;

   public:
    DigitArea(DigitEdit* parent, const rect_t& rect) :
        FormField(parent, rect, etx_textarea_create),
        m_numEdit(parent),
         m_lastValue(-9999999),
          m_cursorPos(CURSOR_ONES)  // Start at ones position
    {
      initAlignment();
      initFocusHandler();
      initCursorCallback();

      update();
    }

    void initAlignment()
    {
      lv_obj_clear_flag(lvobj, LV_OBJ_FLAG_CLICK_FOCUSABLE);

      if (m_numEdit->getTextFlags() & CENTERED)
        etx_obj_add_style(lvobj, styles->text_align_center, LV_PART_MAIN);
      else
        etx_obj_add_style(lvobj, styles->text_align_right, LV_PART_MAIN);

      lv_obj_add_flag(lvobj, LV_OBJ_FLAG_ENCODER_ACCEL);

      // Disable LVGL's click-to-reposition cursor — position managed by << / >> buttons
      lv_textarea_set_cursor_click_pos(lvobj, false);
    }

    void initFocusHandler()
    {
      setFocusHandler([=](bool focus) {
        if (!focus && editMode) {
          // Persist edited value
          if (m_numEdit && m_numEdit->m_onEdited) {
            m_numEdit->m_onEdited(m_numEdit->m_value);
          }
          // Notify FP16 value changed (for real-time label updates)
          if (m_numEdit && m_numEdit->m_onFp16ValueChanged) {
            m_numEdit->m_onFp16ValueChanged();
          }
          // Clear static keyboard pointer to prevent dangling reference
          Fp16Keyboard::setFp16Field(nullptr);
          // Defer setEditMode(false) to next tick so rapid field toggle can
          // establish its edit state first (fixes white-bg race)
          lv_async_call([](void* usr) { ((DigitArea*)usr)->setEditMode(false); }, this);
        }
      });
    }

    void initCursorCallback()
    {
      lv_obj_add_event_cb(lvobj, digitedit_cb, LV_EVENT_KEY, this);

      // Recompute cursor area before each draw from first principles.
      // Avoids stale LVGL geometry cache from async hide/show cycles.
      lv_obj_add_event_cb(lvobj, [](lv_event_t* e) {
        lv_obj_t* obj = lv_event_get_current_target(e);
        if(lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return;
        refreshCursorArea(obj);
      }, LV_EVENT_DRAW_POST_BEGIN, nullptr);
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

    // Apply cursor styling: blue right-side bar, transparent background
    void applyCursorStyle()
    {
      lv_obj_set_style_bg_opa(lvobj, LV_OPA_TRANSP, LV_PART_CURSOR | LV_STATE_EDITED);
      lv_obj_set_style_border_width(lvobj, FP16_CURSOR_BAR_WIDTH, LV_PART_CURSOR);
      lv_obj_set_style_border_side(lvobj, LV_BORDER_SIDE_RIGHT, LV_PART_CURSOR);
      lv_obj_set_style_border_color(lvobj, lv_color_hex(0x0000FF), LV_PART_CURSOR);
      lv_obj_set_style_anim_time(lvobj, DIGITEDIT_CURSOR_BLINK_TIME, LV_PART_CURSOR);
    }

    // Position LVGL cursor highlight at the right side of the active digit
    void highlightDigit()
    {
      if (lvobj == nullptr) return;
      if (lv_obj_has_flag(lvobj, LV_OBJ_FLAG_HIDDEN)) return;

      const char* txt = lv_label_get_text(((lv_textarea_t*)lvobj)->label);
      uint32_t txtLen = _lv_txt_get_encoded_length(txt);
      if (txtLen == 0) return;

      uint32_t charIdx = getCursorCharIndex();
      if (charIdx >= txtLen) charIdx = txtLen - 1;

      applyCursorStyle();
      lv_textarea_set_cursor_pos(lvobj, charIdx);
    }

     // Enter edit mode: reset cursor, enable editing, position cursor
     void enterEditMode()
      {
        m_cursorPos = CURSOR_ONES;
       setEditMode(true);
      lv_obj_add_state(lvobj, LV_STATE_EDITED);
      highlightDigit();
    }

    void onEvent(event_t event) override
    {
      TRACE_WINDOWS("%s received event 0x%X", getWindowDebugString().c_str(), event);

      if (editMode) {
        int value = m_numEdit->m_value;
        bool cursorMoved = false;

        switch (event) {
          case EVT_VIRTUAL_KEY_PLUS:
            value += getCursorStep(m_cursorPos);
            if (value > m_numEdit->vmax) value = m_numEdit->vmax;
            break;

          case EVT_VIRTUAL_KEY_MINUS:
            value -= getCursorStep(m_cursorPos);
            if (value < m_numEdit->vmin) value = m_numEdit->vmin;
            break;

          case EVT_VIRTUAL_KEY_BACKWARD:
          case EVT_KEY_BREAK(KEY_PAGEUP):
            // << moves left: tenths→ones→tens→hundreds
            if (m_cursorPos > CURSOR_HUNDREDS) {
              m_cursorPos--;
              cursorMoved = true;
            }
            break;

          case EVT_VIRTUAL_KEY_FORWARD:
          case EVT_KEY_BREAK(KEY_PAGEDN):
            // >> moves right: hundreds→ones→tenths→thousandths
            if (m_cursorPos < CURSOR_THOUSANDTHS) {
              m_cursorPos++;
              cursorMoved = true;
            }
            break;

            case EVT_VIRTUAL_KEY_DEFAULT:
              value = m_numEdit->vdefault;
              m_cursorPos = CURSOR_ONES;
              break;

            case EVT_VIRTUAL_KEY_MAX:
              value = m_numEdit->vmax;
              m_cursorPos = CURSOR_ONES;
              break;

            case EVT_VIRTUAL_KEY_MIN:
              value = m_numEdit->vmin;
              m_cursorPos = CURSOR_ONES;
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

        // Cursor-only navigation — update display and return early
        if (cursorMoved) {
          update();
          FormField::onEvent(event);
          return;
        }

        m_numEdit->m_value = value;
        lv_label_set_text(m_numEdit->label, m_numEdit->getDisplayVal().c_str());

        // Persist FP16 value to sensor BEFORE update() so _getValue() returns current value
        if (m_numEdit && m_numEdit->_setValue) {
          m_numEdit->_setValue(value);
        }
        if (m_numEdit && m_numEdit->m_onFp16ValueChanged)
          m_numEdit->m_onFp16ValueChanged();

        update();
      }

      FormField::onEvent(event);
    }

    void onClicked() override
    {
      lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());
      if (indev_type == LV_INDEV_TYPE_POINTER) {
        enterEditMode();
      } else {
        if (!editMode) {
          enterEditMode();
        } else {
          changeEnd();
        }
      }
    }

    void setEditMode(bool newEditMode) override
    {
      FormField::setEditMode(newEditMode);
      // Don't hide here — change handler hides AFTER lv_group_focus_obj.
      // Hiding before focus changes container layout, causing scroll-to-show
      // to use wrong geometry (root cause of scroll on click-away).
      if (!newEditMode && lvobj) {
        lv_obj_clear_state(lvobj, LV_STATE_EDITED);
      }
    }

    void openKeyboard() { Fp16Keyboard::open(this); }

    void directEdit() { enterEditMode(); }

    void update()
    {
      if (lvobj != nullptr) {
        // Use lv_textarea_set_text (not lv_label_set_text) to ensure the
        // textarea's full update path runs: string copy, placeholder state,
        // LV_EVENT_VALUE_CHANGED, and ext refresh.
        std::string text = m_numEdit->getDisplayVal();
        lv_textarea_set_text(lvobj, text.c_str());
        m_lastValue = m_numEdit->m_value;
        highlightDigit();
      }
    }

  protected:
    DigitEdit* m_numEdit = nullptr;
    bool m_lastValueSet = false;
    int m_lastValue;       // track last displayed value
     int m_cursorPos = CURSOR_ONES;  // cursor position: thousandths→hundreds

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
          edit->onEvent(EVT_VIRTUAL_KEY_MINUS);
          break;
        case LV_KEY_RIGHT:
          edit->onEvent(EVT_VIRTUAL_KEY_PLUS);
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
    edit = new DigitArea(this,
        {-(PAD_MEDIUM + 2), -(PAD_BORDER * 2),
         lv_obj_get_width(lvobj), lv_obj_get_height(lvobj)});

    edit->setChangeHandler([=]() {
      // Persist final value when keyboard closes
      if (_setValue != nullptr) {
        _setValue(m_value);
      }
      if (m_onEdited != nullptr) {
        m_onEdited(m_value);
      }
      // Update m_value from quantized FP16, clamped to valid range
      m_value = max(vmin, min(_getValue(), vmax));
      update();
      // Restore focus to parent if DigitArea still has focus (normal close).
      // Clear stale LV_STATE_FOCUSED if it lost focus (field transition).
      if (edit->hasFocus())
        lv_group_focus_obj(lvobj);
      else
        lv_obj_clear_state(lvobj, LV_STATE_FOCUSED);
      // Defer hide to next LVGL tick so rapid field toggle can open its edit first
      lv_async_call([](void* usr) { ((DigitArea*)usr)->hide(); }, edit);
    });
  }

  m_container = edit->getFullScreenWindow();
  edit->setEditMode(true);
   edit->m_cursorPos = CURSOR_ONES;

  // Initialize m_value from FP16 source, clamped to valid range
  if (!edit->m_lastValueSet) {
    m_value = max(vmin, min(_getValue(), vmax));
    edit->m_lastValueSet = true;
  }
  edit->update();
  edit->show();

  // Enable editing on the group BEFORE focus so LV_EVENT_FOCUSED handler
  // sees editing=true and sets LV_STATE_EDITED (instead of clearing it)
  lv_group_set_editing(lv_group_get_default(), true);
  lv_group_focus_obj(edit->getLvObj());

  // Re-position cursor after focus — LVGL may have moved it during focus handling
  edit->highlightDigit();

#if defined(HARDWARE_KEYS)
  lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());
  if (indev_type == LV_INDEV_TYPE_POINTER) {
    edit->openKeyboard();
  } else {
    edit->directEdit();
  }
#else
  edit->openKeyboard();
#endif

  // Set FP16 field AFTER openKeyboard() so open()'s clear doesn't undo it
  Fp16Keyboard::setFp16Field(edit);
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
    return "+000.000";  // 3 int + 3 dec, 9 chars
  }

  // For scale (allowSign=false), ensure value is always non-negative
  if (!m_allowSign && value < 0) {
    return "+000.000";  // 3 int + 3 dec, 9 chars
  }

  int sign = '+';
  if (m_allowSign && value < 0) {
    sign = '-';
    value = -value;
  }

  int integerPart = value / FP16_INTERNAL_MULTIPLIER;
  int decimalPart = abs(value % FP16_INTERNAL_MULTIPLIER);

  char buf[32];
  snprintf(buf, sizeof(buf), "%c%03d.%03d", sign, integerPart, decimalPart);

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
