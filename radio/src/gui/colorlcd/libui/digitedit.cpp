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

    // Disable LVGL's click-to-reposition cursor — cursor position is managed exclusively by << / >> buttons
    lv_textarea_set_cursor_click_pos(lvobj, false);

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
        Fp16Keyboard::setFp16Field(nullptr);
        // Defer setEditMode(false) to next LVGL tick so rapid toggle to
        // another field can establish its edit state first (fixes white-bg race)
        lv_async_call([](void* usr) { ((DigitArea*)usr)->setEditMode(false); }, this);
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

    // Position LVGL cursor highlight at the right side of the active digit
     void highlightDigit()
     {
       if (lvobj != nullptr) {
         // Skip when hidden — LVGL cursor geometry is unreliable on invisible objects
         // and corrupts internal state that persists after show()
         if (lv_obj_has_flag(lvobj, LV_OBJ_FLAG_HIDDEN))
           return;

         // Skip when not the focused object — another field owns the cursor
         if (lv_group_get_focused(lv_group_get_default()) != lvobj)
           return;

         lv_textarea_t* ta = (lv_textarea_t*)lvobj;
        const char* txt = lv_label_get_text(ta->label);
        uint32_t txtLen = _lv_txt_get_encoded_length(txt);
        uint32_t charIdx = getCursorCharIndex();

        if (txtLen == 0)
          return;

        if (charIdx >= txtLen) {
          charIdx = txtLen - 1;
        }

        // Apply cursor styling every call (each DigitArea has its own lvobj)
        lv_obj_set_style_bg_opa(lvobj, LV_OPA_TRANSP, LV_PART_CURSOR);
        lv_obj_set_style_border_width(lvobj, 4, LV_PART_CURSOR);
        lv_obj_set_style_border_side(lvobj, LV_BORDER_SIDE_RIGHT, LV_PART_CURSOR);
        lv_obj_set_style_border_color(lvobj, lv_color_hex(0x0000FF), LV_PART_CURSOR);
        lv_obj_set_style_anim_time(lvobj, DIGITEDIT_CURSOR_BLINK_TIME, LV_PART_CURSOR);

        // Refresh label text to force LVGL to recompute char-position geometry.
        // Navigation (<< >>) skips the lv_label_set_text() call that + - applies,
        // leaving LVGL's char-position cache stale. Re-setting the label text
        // triggers the same refresh path as + -, ensuring cursor lands correctly.
        lv_label_set_text(ta->label, m_numEdit->getDisplayVal().c_str());

        lv_textarea_set_cursor_pos(lvobj, charIdx);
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
          if (value > m_numEdit->vmax) {
            if (!m_numEdit->m_allowSign) {
              value = m_numEdit->vmax;
            } else {
              value = m_numEdit->vmin;
            }
          }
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
          m_cursorPos = -3;
          break;

        case EVT_VIRTUAL_KEY_MAX:
          value = m_numEdit->vmax;
          m_cursorPos = -3;
          break;

        case EVT_VIRTUAL_KEY_MIN:
          value = m_numEdit->vmin;
          m_cursorPos = -3;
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

      m_numEdit->m_value = value;  // Update internal value directly
      lv_label_set_text(m_numEdit->label, m_numEdit->getDisplayVal().c_str());

      // Persist FP16 value to sensor BEFORE update() so _getValue() returns the current value
      if (m_numEdit && m_numEdit->_setValue) {
        m_numEdit->_setValue(value);
      }
      if (m_numEdit && m_numEdit->m_onFp16ValueChanged)
        m_numEdit->m_onFp16ValueChanged();

      update();  // Update textarea display (reads _getValue() which is now current)
    }


    FormField::onEvent(event);
  }

   void onClicked() override
   {
     lv_indev_type_t indev_type = lv_indev_get_type(lv_indev_get_act());
     if (indev_type == LV_INDEV_TYPE_POINTER) {
       if (!editMode) {
         m_cursorPos = -3;  // Reset cursor to ones only on initial entry
       }
       setEditMode(true);
       lv_obj_add_state(lvobj, LV_STATE_EDITED);
       highlightDigit();  // Force cursor to managed position (blocks LVGL click-to-reposition)
     } else {
       if (!editMode) {
         m_cursorPos = -3;  // Reset cursor to ones on hardware entry
         setEditMode(true);
         lv_obj_add_state(lvobj, LV_STATE_EDITED);
         highlightDigit();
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
    // NumberEdit's NumberArea stays visible until change handler hides it.
    if (!newEditMode && lvobj) {
      lv_obj_clear_state(lvobj, LV_STATE_EDITED);
    }
  }

  void openKeyboard() { Fp16Keyboard::open(this); }
   void directEdit() {
     m_cursorPos = -3;
     setEditMode(true);
     lv_obj_add_state(lvobj, LV_STATE_EDITED);
     highlightDigit();
   }

    void update()
    {
      if (lvobj != nullptr) {
        int value = m_numEdit->m_value;
        if (value != m_lastValue) {
          lv_textarea_set_text(lvobj, m_numEdit->getDisplayVal().c_str());
          m_lastValue = value;
        }
        highlightDigit();
      }
    }

  protected:
    DigitEdit* m_numEdit = nullptr;
    bool m_lastValueSet = false;
    int m_lastValue;       // track last displayed value
    int m_cursorPos = -3;  // cursor position: -1=hundredths, -2=tenths, -3=ones(start), -4=tens, -5=hundreds, -6=thousands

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
        // Update m_value from quantized FP16 so display shows actual persisted value
        m_value = _getValue();
        update();
        // If DigitArea still has focus (normal close), restore focus to parent DigitEdit
        // If DigitArea lost focus (field transition), clear stale LV_STATE_FOCUSED to
        // prevent dual focus outlines on both old and new fields
        if (edit->hasFocus())
          lv_group_focus_obj(lvobj);
        else
          lv_obj_clear_state(lvobj, LV_STATE_FOCUSED);
        // Defer hide to next LVGL tick so rapid toggle to another field
        // can open its edit before this one is hidden (fixes white-bg race)
        lv_async_call([](void* usr) { ((DigitArea*)usr)->hide(); }, edit);
    });
  }
  m_container = edit->getFullScreenWindow();
  edit->setEditMode(true);
  edit->m_cursorPos = -3;  // Reset cursor to ones on every open

  // Initialize m_value from FP16 source (only done once at open)
  if (!edit->m_lastValueSet) {
    m_value = _getValue();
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
    // Simulator: always open keyboard for pointer input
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
