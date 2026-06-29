/*
 * Copyright (C) EdgeTX
 *
 * Based on code named
 *   opentx - https://github.com/opentx/opentx
 *   th9x - http://code.google.com/p/th9x
 *   er9x - http://code.google.com/p/er9x
 *   gruvin9x - http://code.google.com/p/gruvin9x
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

#include "fp16spinbox.h"
#include "fp16.h"
#include <cmath>

Fp16SpinBox::Fp16SpinBox(QWidget *parent)
  : QDoubleSpinBox(parent), m_field(nullptr), m_allowSign(false)
{
  setDecimals(FP16_DECIMALS);
  if (m_allowSign) {
    setRange((double)FP16_OFFSET_MIN / FP16_INTERNAL_MULTIPLIER, (double)FP16_OFFSET_MAX / FP16_INTERNAL_MULTIPLIER);
  } else {
    setRange((double)FP16_SCALE_MIN / FP16_INTERNAL_MULTIPLIER, (double)FP16_SCALE_MAX / FP16_INTERNAL_MULTIPLIER);
  }
  setSingleStep(1.0 / FP16_INTERNAL_MULTIPLIER);

  connect(this, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
          this, &Fp16SpinBox::onValueChanged);
}

Fp16SpinBox::~Fp16SpinBox()
{
}

void Fp16SpinBox::setField(unsigned int & field, GenericPanel * panel)
{
  m_field = &field;
  setPanel(panel);
  updateValue();
}

void Fp16SpinBox::setRange(double minVal, double maxVal)
{
  QDoubleSpinBox::setMinimum(minVal);
  QDoubleSpinBox::setMaximum(maxVal);
}

void Fp16SpinBox::setAllowSign(bool allow)
{
  m_allowSign = allow;
  if (allow) {
    setRange((double)FP16_OFFSET_MIN / FP16_INTERNAL_MULTIPLIER, (double)FP16_OFFSET_MAX / FP16_INTERNAL_MULTIPLIER);
  } else {
    setRange((double)FP16_SCALE_MIN / FP16_INTERNAL_MULTIPLIER, (double)FP16_SCALE_MAX / FP16_INTERNAL_MULTIPLIER);
  }
}

void Fp16SpinBox::updateValue()
{
  if (m_field) {
    double value = (double)fp16_to_float((uint16_t)*m_field);
    setValue(value);
  }
}

void Fp16SpinBox::onValueChanged(double value)
{
  if (m_field && !lock()) {
    // Clamp value to range before encoding
    double clamped = qBound((double)minimum(), value, (double)maximum());
    
    // Round to 2 decimal places for consistent FP16 encoding
    double rounded = std::round(clamped * 100.0) / 100.0;
    
    // Encode as FP16 and store (cast to/from uint16_t for proper bit pattern)
    *m_field = (unsigned int)float_to_fp16((float)rounded);
    
    emit currentDataChanged(*m_field);
    dataChanged();
  }
}
