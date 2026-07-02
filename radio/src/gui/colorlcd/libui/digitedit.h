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

#pragma once

#include "form.h"
#include "button.h"
#include <functional>
#include "keyboard_fp16.h"

class DigitArea;

class DigitEdit : public TextButton
{
 public:
  DigitEdit(Window* parent, const rect_t& rect, int vmin, int vmax,
            std::function<int()> getValue,
            std::function<void(int)> setValue = nullptr,
            LcdFlags textFlags = 0);

#if defined(DEBUG_WINDOWS)
  std::string getName() const override
  {
    return "DigitEdit";
  }
#endif

   virtual void update();

   int getEditingValue() const { return edit ? m_value : _getValue(); }

   // Get the FP16 encoding of the current internal value (for display/debugging)
   uint16_t getFp16Value() const;

   // Set value and encode to FP16 (public interface matching NumberEdit)
   void setValue(int value);

    // Clear FP16 keyboard field and editing child after mode changes
    void cancelEdit() { NumberKeyboard::clearFp16Field(); edit = nullptr; }

   void setDefault(int value) { vdefault = value; }
   void setAllowSign(bool allow) { m_allowSign = allow; }

   using OnEditedHandler = std::function<void(int)>;
   void setOnEditedHandler(OnEditedHandler handler) { m_onEdited = std::move(handler); }
   using OnFp16ValueChanged = std::function<void()>;
   void setOnFp16ValueChanged(OnFp16ValueChanged handler) { m_onFp16ValueChanged = std::move(handler); }

 protected:
  friend class DigitArea;

   DigitArea* edit = nullptr;
   std::function<int()> _getValue;
   std::function<void(int)> _setValue;
   OnEditedHandler m_onEdited;
   OnFp16ValueChanged m_onFp16ValueChanged;
   int m_value = 0;
   int vdefault = 0;
   int vmin;
   int vmax;
   bool m_allowSign = false;
   Window* m_container = nullptr;

  std::string getDisplayVal();
  void openEdit();
};
