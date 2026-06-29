# FP16 Telemetry Scale/Offset — DigitEdit Implementation

## Overview

FP16 mode for telemetry sensor Scale and Offset fields uses a cursor-based digit editing interface (DigitEdit) built on the existing NumberEdit widget. This replaced the legacy LVGL spinbox approach (fp16scaleedit).

## Implementation Summary

### Files Modified
- `radio/src/fp16.h` — Added FP16 constants (SCALE_MIN/MAX, OFFSET_MIN/MAX, DECIMALS, INTERNAL_MULTIPLIER)
- `radio/src/gui/colorlcd/libui/numberedit.h` — Added fp16Mode, decimals, cursorPos, allowSign fields
- `radio/src/gui/colorlcd/libui/numberedit.cpp` — Extended NumberArea for FP16 cursor-based editing
- `radio/src/gui/colorlcd/libui/keyboard_number.h` — Added cursorLeft/cursorRight/decDigit/incDigit methods
- `radio/src/gui/colorlcd/libui/keyboard_number.cpp` — Changed button behavior for FP16 mode
- `radio/src/gui/colorlcd/model/model_telemetry.cpp` — Replaced Fp16ScaleEdit with NumberEdit for SCALE/OFFSET

### Files Deleted
- `radio/src/gui/colorlcd/libui/fp16scaleedit.h` — Legacy spinbox widget
- `radio/src/gui/colorlcd/libui/fp16scaleedit.cpp` — Legacy spinbox implementation

## FP16 Constants (radio/src/fp16.h)

```cpp
constexpr int32_t FP16_SCALE_MIN = 1;         // displayed: 0.01
constexpr int32_t FP16_SCALE_MAX = 100000;    // displayed: 1000.00
constexpr int32_t FP16_OFFSET_MIN = -100000;  // displayed: -1000.00
constexpr int32_t FP16_OFFSET_MAX = 100000;   // displayed: +1000.00
constexpr int32_t FP16_DECIMALS = 2;          // always 2 decimal places
constexpr int32_t FP16_INTERNAL_MULTIPLIER = 100; // step value divisor
```

## NumberEdit FP16 Fields

| Field | Type | Description |
|-------|------|-------------|
| `decimals` | int | Number of decimal places (e.g., 2 for "X.XX") |
| `cursorPos` | int | Cursor: -1=ones, -2=tenths, -3=hundredths |
| `fp16Mode` | bool | Enable FP16 digit-editing behavior |
| `allowSign` | bool | Allow +/- button to toggle sign (false for scale) |

## Button Behavior Comparison

| Button | Normal Mode | FP16 Mode (SCALE) | FP16 Mode (OFFSET) |
|--------|-------------|-------------------|--------------------|
| `<<` / `<-` | ±fastStep×step on value | Move cursor left (clamp at -1) | Same |
| `>>` / `->` | ±fastStep×step on value | Move cursor right (clamp at -decimals) | Same |
| `-` | ±step on value | Digit at cursor: -stepValue(cursorPos) | Same |
| `+` | ±step on value | Digit at cursor: +stepValue(cursorPos) | Same |
| `MIN` | Set vmin (cursor stays) | Set vmin (cursor stays) | Same |
| `MAX` | Set vmax (cursor stays) | Set vmax (cursor stays) | Same |
| `DEF` | Set vdefault (cursor stays) | Set vdefault (cursor stays) | Same |
| `+/-` | Toggle sign | **No-op** (scale is positive only) | Toggle sign, clamp to [vmin,vmax] |

## Cursor Step Values

| Cursor position | Displayed digit | Internal step value |
|-----------------|-----------------|--------------------|
| -1 (ones) | X | step × 100 |
| -2 (tenths) | .X | step × 10 |
| -3 (hundredths) | ..X | step × 1 |

## Visual Changes in FP16 Mode

- Keyboard buttons change from `<< >>` to `<- ->` (cursor movement indicator)
- Cursor highlights digit position with colored background (`COLOR_THEME_FOCUS_INDEX`, 50% opacity)
- Cursor does NOT wrap at max/min position

## Usage in model_telemetry.cpp

```cpp
// SCALE field (no sign toggle)
auto numEdit = new NumberEdit(parent, {x, y, NUM_EDIT_W, 0},
    FP16_SCALE_MIN, FP16_SCALE_MAX,
    [=]() -> int { return (int)(fp16_to_float(sensor->fp16.scale) * FP16_INTERNAL_MULTIPLIER); },
    [=](int value) {
        sensor->fp16.scale = float_to_fp16((float)value / FP16_INTERNAL_MULTIPLIER);
        sensor->useFp16 = (sensor->fp16.scale != 0);
        SET_DIRTY();
        telemetryItems[index].clear();
    }, RIGHT);
numEdit->setDecimals(FP16_DECIMALS);
numEdit->setFp16Mode(true);
numEdit->setAllowSign(false);

// OFFSET field (sign toggle enabled)
auto numEdit = new NumberEdit(parent, {x, y, NUM_EDIT_W, 0},
    FP16_OFFSET_MIN, FP16_OFFSET_MAX,
    [=]() -> int { return (int)(fp16_to_float(sensor->fp16.offset) * FP16_INTERNAL_MULTIPLIER); },
    [=](int value) {
        sensor->fp16.offset = float_to_fp16((float)value / FP16_INTERNAL_MULTIPLIER);
        SET_DIRTY();
        telemetryItems[index].clear();
    }, RIGHT);
numEdit->setDecimals(FP16_DECIMALS);
numEdit->setFp16Mode(true);
numEdit->setAllowSign(true);
```

## Build Notes

- ARM firmware uses `-fno-rtti` — `dynamic_cast` not permitted. Use direct casts:
  ```cpp
  // Wrong (fails on firmware):
  if (field && dynamic_cast<NumberEdit*>(field)) { ... }
  
  // Right:
  if (field && ((NumberEdit*)field)->getFp16Mode()) { ... }
  ```
