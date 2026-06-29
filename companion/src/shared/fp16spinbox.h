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

#pragma once

#include "autowidget.h"

#include <QDoubleSpinBox>
#include <QString>

class Fp16SpinBox : public QDoubleSpinBox, public AutoWidget
{
  Q_OBJECT

  public:
    explicit Fp16SpinBox(QWidget * parent = nullptr);
    virtual ~Fp16SpinBox();

    virtual void updateValue();

    void setField(unsigned int & field, GenericPanel * panel = nullptr);
    void setRange(double minVal = 0.01, double maxVal = 99.99);
    void setAllowSign(bool allow = true);

  signals:
    void currentDataChanged(uint16_t value);

  protected slots:
    void onValueChanged(double value);

  private:
    unsigned int *m_field;
    bool m_allowSign = false;
};
