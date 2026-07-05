# FP16 Telemetry Sensor Scaling — DigitEdit Implementation

## Overview

This PR adds **FP16 mode** to custom telemetry sensor scaling, replacing the legacy integer-based Ratio/Offset fields with high-precision floating-point Scale/Offset fields. FP16 mode uses IEEE 754 binary16 (half-precision) encoding for scale and offset values, enabling sub-unit scaling factors (e.g., 0.73, 1.42) that were impossible with the legacy integer ratio (0-255).

A new `DigitEdit` widget provides digit-by-digit editing with a positional cursor, matching the precision requirements of FP16 values (~3 significant digits, 2 decimal places).

## Motivation

### Legacy Ratio/Offset Limitations

The existing sensor scaling uses:
- **Ratio**: integer 0-255 (where 255 = 1.00x), displayed as percentage
- **Offset**: integer -32768 to 32767

This means scale factors must be whole-number ratios of 255. For example:
- 128/255 ≈ 0.50x (closest you can get to 0.5x)
- No way to set 0.73x, 1.42x, or any non-integer-ratio scale
- Offset precision is limited to whole sensor units

### FP16 Mode Solution

FP16 mode stores scale and offset as IEEE 754 binary16 (`uint16_t`), supporting:
- **Scale**: 0.00 to 9999.99 (unsigned, 2 decimal places)
- **Offset**: -9999.99 to 9999.99 (signed, 2 decimal places)
- Values are round-tripped through FP16 encoding to ensure "get what you see" precision

## How FP16 Encoding Works

### IEEE 754 Binary16 Format

```
| Sign (1 bit) | Exponent (5 bits, bias 15) | Mantissa (10 bits) |
```

- **Range**: ~6.1e-5 to 65504
- **Precision**: ~3 significant decimal digits
- **Storage**: `uint16_t` in `sensor->fp16.scale` and `sensor->fp16.offset`

### Encoding/Decoding (`radio/src/fp16.h`)

**`float_to_fp16(float)`** — encodes a float to FP16:
1. Extracts sign, exponent, and mantissa from the IEEE 754 binary32 representation
2. Rebases exponent bias from 127 to 15
3. Keeps top 10 of 23 mantissa bits (shifts right by 13)
4. Round-to-nearest-ties-to-even on discarded bits
5. Handles special cases: zero, subnormal, infinity, NaN, overflow

**`fp16_to_float(uint16_t)`** — decodes FP16 to float:
1. Extracts sign, exponent, and mantissa from the 16-bit value
2. Rebases exponent bias from 15 to 127
3. Shifts mantissa to 23 bits
4. Handles subnormal normalization and special values

### Internal Representation

The UI works in integer space to avoid floating-point accumulation errors during editing:

```
Internal integer = float_value × 100
Display: "+0000.00" format (9 chars, always signed)
```

For example, scale = 1.42 is stored internally as `142`. When persisted:
1. `142 / 100.0f = 1.42f`
2. `float_to_fp16(1.42f)` → `uint16_t` stored in sensor
3. On readback: `fp16_to_float(stored) × 100 + 0.5f` → quantized integer

The green FP16 feedback label next to each field shows the actual FP16-quantized value in real time, so the user sees the precision loss from FP16 encoding immediately.

## EEPROM Storage

### Union Overlay — Zero-Cost Addition

FP16 scale/offset data is stored in the existing `TelemetrySensor` struct (`datastructs_private.h:439-466`) using a **union overlay** with the legacy ratio/offset fields. Both interpretations occupy the **same 4 bytes** in EEPROM:

```cpp
union {
  struct {
    uint16_t ratio;   // legacy: 0..255 (displayed as %)
    int16_t  offset;  // legacy: -32768..32767
  } custom;           // 4 bytes total

  struct {
    uint16_t scale;   // FP16-encoded multiplier (uint16_t IEEE 754 binary16)
    uint16_t offset;  // FP16-encoded additive offset (uint16_t, signed via FP16)
  } fp16;             // 4 bytes total — same bytes as custom

  // ... other union members (cell, calc, consumption, dist, param)
}
```

| Field | Legacy (`custom`) | FP16 (`fp16`) | Bytes |
|-------|-------------------|---------------|-------|
| Scale/Ratio | `uint16_t ratio` (0-255) | `uint16_t scale` (FP16) | +0..1 |
| Offset | `int16_t offset` (-32768..32767) | `uint16_t offset` (FP16 signed) | +2..3 |

**No increase in EEPROM size** — the `fp16` struct overlays the `custom` struct. When `useFp16` is set, the firmware interprets those 4 bytes as two FP16 values; when clear, as integer ratio/offset.

### Mode Flag — Bit Field Packing

The `TelemetrySensor` struct uses `uint8_t` bit fields packed by the compiler (`__attribute__((packed))`). Consecutive bit fields of the same type are packed into the same storage byte. The flags are arranged across two tightly packed bytes:

```
Byte A (type/unit byte):          Byte B (flags byte):
  bit 0: type:1                      bits 0-1: prec:2
  bit 1: spare1:1 (unused)           bit 2: autoOffset:1
  bits 2-7: unit:6                   bit 3: filter:1
  [8 bits — full]                    bit 4: logs:1
                                     bit 5: persistent:1
                                     bit 6: onlyPositive:1
                                     bit 7: useFp16:1 ← FP16 mode flag
                                     [8 bits — full]
```

Both bytes are completely full — no wasted bits. `useFp16` occupies bit 7 of byte B, completing the flags byte alongside `prec`, `autoOffset`, `filter`, `logs`, `persistent`, and `onlyPositive`. The `spare1:1` bit in byte A is unused and verified never referenced by any code.

### Verification — Bit 7 of Byte B is Safe

The following verifications confirm bit 7 of byte B has no legacy conflicts:

1. **All accesses use named bit field**: Every reference to `useFp16` in the codebase uses `sensor->useFp16` (the named C bit field). Zero instances of direct bit manipulation (`&`, `|`, `^`, `~`, `<<`, `>>`) on the raw flags byte were found.

2. **Assignments are boolean-only**: The only writes to `useFp16` are `sensor->useFp16 = (sensor->fp16.scale != 0)` — setting the bit to 0 or 1. No code manipulates adjacent bits.

3. **YAML serialization treats position as padding**: All 22 target YAML datastructs files (`yaml_datastructs_*.cpp`) have `YAML_PADDING(1)` at the `useFp16` bit position. Model import from YAML always initializes `useFp16 = 0` (legacy mode) — the correct default.

4. **Struct operations are safe**: `memclear()` on sensor deletion zeroes all bits including `useFp16` → legacy default. `offsetof(TelemetrySensor, param)` in the YAML union selector is compiler-computed, not hardcoded. Companion `memcpy` operates on its own `SensorData` struct, not the packed radio layout.

5. **No model version migration code** assumes specific bit positions for this byte.

6. **No raw byte-level access** to `TelemetrySensor` flags exists anywhere in the codebase.

The flag is marked `SKIP` in the model schema (not exposed in YAML export/import) and acts as a runtime selector:
- **Set (1)**: firmware reads `sensor->fp16.scale` and `sensor->fp16.offset`, UI shows Scale/Offset fields
- **Clear (0)**: firmware reads `sensor->custom.ratio` and `sensor->custom.offset`, UI shows Ratio/Offset fields

`useFp16` is only referenced by FP16-related code paths: telemetry computation (`telemetry_sensors.cpp:721`), color LCD UI (`model_telemetry.cpp:521,552,673,675,705`), B&W LCD UIs (`model_telemetry_sensor.cpp` 212x64 and 128x64), and Companion. No conflicts with other subsystems.

### Total EEPROM Impact

Per sensor: **+0 bytes** — `useFp16` is a 1-bit field packed into an existing `uint8_t` byte (bit 7 of byte B, which already exists to hold the other sensor flags). The FP16 data itself is also **0 bytes added** (union overlay reuses the existing 4-byte `custom` slot).

## How DigitEdit Works

### Architecture

`DigitEdit` extends `TextButton` and creates a `DigitArea` (extends `FormField`) overlay when activated:

```
DigitEdit (TextButton)
  └── DigitArea (FormField + Fp16EditCallback)
        ├── lv_textarea (etx_textarea_create) — displays "+XXXX.XX"
        └── NumberKeyboard — on-screen keypad for FP16 editing
```

### Cursor Positioning

The cursor operates on 6 digit positions, indexed negatively:

| cursorPos | Position    | Step   | charIdx |
|-----------|-------------|--------|---------|
| -6        | thousands   | 100000 | 1       |
| -5        | hundreds    | 10000  | 2       |
| -4        | tens        | 1000   | 3       |
| -3        | ones (start)| 100    | 4       |
| -2        | tenths      | 10     | 5       |
| -1        | hundredths  | 1      | 6       |

Lookup tables (`cursorStepTable[]`, `cursorCharIndex[]`) map cursor position to step value and character index for O(1) access.

### Cursor Styling

Uses LVGL's native cursor on `LV_PART_CURSOR`:
- **Style**: right border only (`LV_BORDER_SIDE_RIGHT`)
- **Width**: 4px
- **Color**: blue (`0x0000FF`)
- **Blink**: 400ms (`DIGITEDIT_CURSOR_BLINK_TIME`)
- **Position**: set to `charIdx` of the active digit character

### Input Handling

**Touchscreen (keyboard)**: `NumberKeyboard` with custom button map:
```
<<   -   +   >>
MIN  DEF  +/-  MAX
```

- `<<` / `>>` — move cursor left/right (more/less significant digit)
- `-` / `+` — decrement/increment active digit by cursor step
- `MIN` / `MAX` — set to min/max value
- `DEF` — reset to default
- `+/-` — toggle sign (offset only; scale is unsigned)

**Encoder (hardware)**:
- LEFT/RIGHT keys → cursor movement
- ROTARY → +/- increment/decrement
- Physical buttons mapped per radio model (SYS/MDL/TELE/PGUP/PGDN)

**Auto-repeat suppression**: LVGL button matrices auto-repeat while held. A static `_fp16LastBtn` tracks the last processed button ID; repeated `VALUE_CHANGED` events for the same button are discarded until `RELEASED`/`CANCEL` resets tracking.

### Value Flow

```
User presses "+" on cursor at ones (step=100)
  → DigitArea::onEvent(EVT_VIRTUAL_KEY_PLUS)
  → m_numEdit->m_value += 100           // internal integer
  → lv_label_set_text(label, ...)       // update parent label immediately
  → m_numEdit->_setValue(value)         // encode to FP16, persist to sensor
  → m_numEdit->m_onFp16ValueChanged()   // fire callback → green label updates
  → update()                            // refresh textarea with _getValue()
```

Critical: `_setValue()` is called **before** `update()` so that `_getValue()` (which decodes from the FP16-encoded sensor value) returns the current value.

### Focus and Scroll Behavior

**Opening**: `lv_group_set_editing(true)` is called BEFORE `lv_group_focus_obj(edit->getLvObj())` so that LVGL's `LV_EVENT_FOCUSED` handler sees `editing=true` and sets `LV_STATE_EDITED` (which triggers the cursor styling).

**Closing (click-away)**: The change handler restores focus to the parent DigitEdit, THEN hides the DigitArea. Hiding must happen AFTER focus restore because hiding the DigitArea changes the container's content size, and `LV_OBJ_FLAG_SCROLL_ON_FOCUS` would use the wrong geometry to scroll the container.

## SensorEditWindow Integration

### Mode Toggle

The "FP16 Mode" toggle is visible only for `TELEM_TYPE_CUSTOM` sensors. When toggled:
- **ON**: initializes `sensor->fp16.scale = float_to_fp16(1.0f)`, `sensor->fp16.offset = 0`
- **OFF**: initializes `sensor->custom.ratio = 1`, `sensor->custom.offset = 0`
- Cancels any active DigitEdit sessions, clears telemetry cache, refreshes displays

### Field Setup

**Scale field** (`model_telemetry.cpp:698-720`):
```cpp
scaleDigitEdit = new DigitEdit(
    parent, {x, y, EDIT_FLD_WIDTH, 0},
    FP16_SCALE_MIN, FP16_SCALE_MAX,       // [0, 999999]
    [=]() -> int {                        // _getValue: decode FP16
      return (int)(fp16_to_float(sensor->fp16.scale) * 100 + 0.5f);
    },
    [=](int value) {                      // _setValue: encode to FP16
      sensor->fp16.scale = float_to_fp16((float)value / 100.0f);
      sensor->useFp16 = (sensor->fp16.scale != 0);
      SET_DIRTY();
    },
    RIGHT);
scaleDigitEdit->setDefault(100);          // 1.00
scaleDigitEdit->setAllowSign(false);      // unsigned
```

**Offset field** (`model_telemetry.cpp:722-743`): same structure, signed, default 0.

### Green FP16 Feedback Label

Each field has an adjacent `StaticText` with `lightgreen` background that shows the FP16-quantized value. Updated in real time via `setOnFp16ValueChanged` callback. The round-trip is:

```
Internal int → float → fp16 → float → rounded int → formatted string
```

This lets the user see precision loss from FP16 encoding immediately (e.g., entering 99.99 may display as 100.00).

## Files Changed

| File | Changes |
|------|---------|
| `radio/src/fp16.h` | FP16 encode/decode, rounding helpers, constants |
| `radio/src/gui/colorlcd/libui/digitedit.cpp` | DigitEdit + DigitArea implementation |
| `radio/src/gui/colorlcd/libui/digitedit.h` | DigitEdit header |
| `radio/src/gui/colorlcd/libui/keyboard_number.cpp` | FP16 button dispatch, auto-repeat suppression |
| `radio/src/gui/colorlcd/libui/etx_lv_theme.cpp` | Removed default cursor styling (DigitEdit applies its own) |
| `radio/src/gui/colorlcd/model/model_telemetry.cpp` | SensorEditWindow: FP16 mode toggle, Scale/Offset fields, green labels |

## Bugs Fixed During Development

1. **No cursor highlight on hardware** — `lv_group_set_editing(true)` must precede `lv_group_focus_obj` so LVGL sets `LV_STATE_EDITED`
2. **Cursor cutting into digit** — switched to `LV_BORDER_SIDE_RIGHT` at `charIdx`
3. **Cursor styling only on first instance** — removed `static bool styled` guard (shared across instances)
4. **No cursor after sensor reopen** — `edit->setEditMode(true)` must be called every open, not just first creation
5. **First +/- doesn't update textarea** — `_setValue(value)` must be called before `update()` so `_getValue()` returns current value
6. **Click-away leaves cursor visible** — focus handler + `setEditMode(false)` override for cleanup
7. **Cursor retains last position on reopen; click repositions it** — reset `m_cursorPos = -3` every open; disabled LVGL click-to-reposition
8. **Cursor jumping on encoder/keyboard input** — LVGL button auto-repeat suppressed via `_fp16LastBtn` tracking
9. **Window scrolls on click-away** — `hide()` in `setEditMode(false)` changed container layout before `lv_group_focus_obj` ran; moved hide to change handler after focus restore
10. **Focus transfers to Name field on click-away** — `lv_group_focus_obj(lvobj)` in change handler restores focus to parent
11. **+/− wrapping for unsigned fields** — scale clamps at vmax instead of wrapping to vmin
12. **Cursor position misalignment on navigation** — `highlightDigit()` skipped `lv_label_set_text()` (which refreshes LVGL char-position geometry cache), causing `<<`/`>>` navigation to land cursor at wrong pixel offset. Fixed by adding `lv_label_set_text(ta->label, ...)` before `lv_textarea_set_cursor_pos()` in `highlightDigit()`, matching the `+`/`-` refresh path. Added guards: `LV_OBJ_FLAG_HIDDEN` (skip cursor ops on invisible lvobj), `lv_group_get_focused()` (skip when unfocused), `txtLen == 0` (prevent `uint32_t` underflow). Added post-focus `highlightDigit()` call after `lv_group_focus_obj()` in `openEdit()`.
13. **Intermittent cursor misalignment after initial fix** — `lv_textarea_set_text()` resync was insufficient; replaced with `lv_label_set_text(ta->label, ...)` to force LVGL's char-position geometry recomputation.
14. **Cursor not reset on [min]/[def]/[max]** — added `m_cursorPos = -3` reset when preset buttons are pressed.
15. **Dual focus outline on field transition** — clicking directly from Scale to Offset (without clicking away first) left both fields showing the bold blue focus box. Root cause: `openEdit()` added `LV_STATE_FOCUSED` to DigitEdit lvobj, but it was never cleared. During field transitions, the old DigitArea lost focus before `changeEnd()` fired, so the old DigitEdit's `LV_STATE_FOCUSED` persisted. Fixed by adding `hasFocus()` guard (matching `NumberEdit` pattern) and clearing `LV_STATE_FOCUSED` from DigitEdit lvobj when DigitArea has lost focus.

## Testing

### Simulator

```bash
cmake --build build/simu --target libsimulator --parallel 12
cp build/simu/plugins/libedgetx-tx16smk3-simulator.dylib build/simu/simulator.app/Contents/MacOS/
open build/simu/simulator.app
```

1. Go to Model Setup → Sensors
2. Select a custom sensor (e.g., V1)
3. Enable "FP16 Mode" toggle
4. Edit Scale field — verify:
   - Cursor appears at ones digit on open
   - `<<` / `>>` move cursor between digit positions
   - `-` / `+` increment/decrement active digit
   - Green label updates in real time
   - Click-away dismisses edit, focuses Scale field, no scroll
5. Edit Offset field — verify sign toggle works, negative values display correctly
6. **Field transition**: click Scale to enter edit, then click Offset directly (without clicking away first) — verify only Offset shows focus outline, Scale's focus outline disappears
7. **Preset buttons**: press `[min]`, `[def]`, `[max]` — verify cursor returns to ones position
8. **Cursor position persistence**: close and reopen edit — verify cursor starts at ones position
9. Toggle FP16 Mode OFF — verify Ratio/Offset fields appear with defaults
10. Toggle back ON — verify Scale/Offset fields reappear with defaults

### Hardware

Same steps on actual radio. Verify:
- Cursor highlight visible (blue right border, 400ms blink)
- Encoder input works (LEFT/RIGHT for cursor, ROTARY for +/-)
- Physical buttons mapped correctly per radio model

## Legacy Behavior (Unchanged)

- **NumberEdit (Ratio, non-FP16)**: green background when editing, no cursor styling
- **TextEdit**: unchanged
- Legacy integer Ratio/Offset fields remain available when FP16 mode is OFF
