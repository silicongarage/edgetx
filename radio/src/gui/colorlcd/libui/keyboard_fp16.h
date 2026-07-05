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

#include "keyboard_base.h"

// Interface class that DigitArea can inherit to work with Fp16Keyboard
class Fp16EditCallback
{
 public:
  virtual ~Fp16EditCallback() = default;
  virtual void decLarge() = 0;
  virtual void decSmall() = 0;
  virtual void incSmall() = 0;
  virtual void incLarge() = 0;
  virtual void setMIN() = 0;
  virtual void setMAX() = 0;
  virtual void setDEF() = 0;
  virtual void changeSign() = 0;
};

// Dispatch hardware PAGEUP/PAGEDN events to FP16 edit field when active
// Returns true if the event was handled by FP16 editing
bool dispatchFp16HardwareEvent(event_t evt);

class Fp16Keyboard : public Keyboard
{
 public:
  Fp16Keyboard();
  ~Fp16Keyboard() override;

#if defined(DEBUG_WINDOWS)
  std::string getName() const override { return "Fp16Keyboard"; }
#endif

  static void open(FormField* field);
  static void setFp16Field(Fp16EditCallback* edit);
  static void clearFp16Field();

  void handleEvent(const char* btn);

 protected:
  void decLarge();
  void decSmall();
  void incSmall();
  void incLarge();
  void setMIN();
  void setMAX();
  void setDEF();
  void changeSign();

#if defined(HARDWARE_KEYS)
  void onPressSYS() override;
  void onLongPressSYS() override;
  void onPressMDL() override;
  void onLongPressMDL() override;
  void onPressTELE() override;
  void onLongPressTELE() override;
  void onPressPGUP() override;
  void onPressPGDN() override;
  void onLongPressPGUP() override;
  void onLongPressPGDN() override;
#endif

  static Fp16Keyboard* _instance;
};
