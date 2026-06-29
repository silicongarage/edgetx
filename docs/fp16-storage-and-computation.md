# FP16 Telemetry Scaling — Storage & Computation Report

This document explains how telemetry sensor data is stored in the union structure and computed for both Ratio Mode (legacy) and FP16 Mode.

---

## Part 1: How Values Are Stored in the Telemetry Data Union

### Union Structure (`datastructs_private.h:438-465`)

The `TelemetrySensor` struct has a single shared union (`cfg`) that overlays different sub-structs at the same memory address. Only one sub-struct is "active" depending on `useFp16`:

```c
union cfg {
    // ── Ratio Mode (useFp16=0) ─────────────────────
    struct {
      uint16_t ratio;     // legacy: 0..MIXSRC_MAX_VALUE (displayed as %)
      int16_t  offset;    // legacy: additive offset
    } custom;

    // ── FP16 Mode (useFp16=1) ───────────────────────
    struct {
      uint16_t scale;     // FP16: half-precision float multiplier (stored as uint16_t)
      uint16_t offset;    // FP16: half-precision additive offset (stored as uint16_t, signed)
    } fp16;

    // ... other sub-structs (cell, calc, consumption, dist) also share this space
};
```

**Key points about the union:**
- `custom.ratio` and `fp16.scale` occupy the **same 2-byte memory location** (first 16 bits)
- `custom.offset` and `fp16.offset` occupy the **same 2-byte memory location** (second 16 bits)
- They are never used simultaneously — `useFp16` selects which interpretation is active

**When useFp16=0 (Ratio Mode):**
| Field | Storage Type | Raw Range | Meaning |
|---|---|---|---|
| `custom.ratio` | uint16_t | 0 to 32768 (MIXSRC_MAX_VALUE) | Integer "ratio" (displayed as % of max) |
| `custom.offset` | int16_t | -32768 to +32767 | Integer additive offset |

**When useFp16=1 (FP16 Mode):**
| Field | Storage Type | Raw Range | Meaning |
|---|---|---|---|
| `fp16.scale` | uint16_t (FP16 bits) | 0x0000 to ~0x7BFF | IEEE 754 half-precision float multiplier |
| `fp16.offset` | uint16_t (FP16 bits) | 0x8000 to ~0x7BFF | IEEE 754 half-precision float, signed via sign bit |

**FP16 encoded examples:**
| Decimal Value | FP16 Hex | FP16 Decimal (uint16_t) |
|---|---|---|
| 0.0 (neutral offset) | 0x0000 | 0 |
| 1.0 (neutral multiplier) | 0x3C00 | 15360 |
| 3.14 (scale) | 0x4248 | 16968 |
| -1.0 (negative offset) | 0xBC00 | 48128 |
| -2.5 (negative offset) | 0xC100 | 49408 |

---

## Part 2: Data Flow — User Input → Storage → Final Scaled Value

### RATIO MODE (useFp16=0)

#### User Input → Storage

```
User enters ratio: 512    in NumberEdit widget (0..32768 range)
User enters offset: -15   in NumberEdit widget (-32768..+32768 range)
```

**Direct integer assignment into union:**
```c
sensor->custom.ratio = 512;     // uint16_t stored as-is (0x0200)
sensor->custom.offset = -15;    // int16_t stored as-is (0xFF71 two's complement)
```

**Memory in union at cfg offset:**
| Bytes | Field | Raw Value | Display Value |
|---|---|---|---|
| [0-1] | ratio | 0x0200 (512) | displayed as ~201% via `(ratio*1000)/255` |
| [2-3] | offset | 0xFF71 (-15) | "-15" |

#### Final Computation (`telemetry_sensors.cpp:720-728`)

```cpp
// Step 1: Multiply raw sensor value by ratio, with rounding correction
value = (custom.ratio * raw_value + 122) / 255;
// Example: (512 * 100 + 122) / 255 = 51322 / 255 = 201

// Step 2: Add integer offset
value += custom.offset;
// Example: 201 + (-15) = 186

// Step 3: Apply onlyPositive clipping if set
if (value < 0 && onlyPositive) value = 0;
```

**Formula:** `result = (ratio * raw_value + 122) / 255 + offset`

- The `+ 122` is a rounding correction (≈0.48, to approximate ceiling division)
- The division by 255 converts the ratio (0..32768) into a percentage-like scaling factor
- All arithmetic is integer math — no floating-point operations

---

### FP16 MODE (useFp16=1)

#### User Input → Storage

```
User enters scale: 3.14    in DigitEdit widget (0.01..9999.99 range)
User enters offset: -2.50  in DigitEdit widget (-9999.99..+9999.99 range)
```

**DigitEdit callbacks encode via FP16 functions:**

```cpp
// Scale setter (model_telemetry.cpp line 678):
sensor->fp16.scale = float_to_fp16(3.14f);  // → 0x4248 (16968 uint16_t)

// Offset setter (model_telemetry.cpp line 693):
sensor->fp16.offset = float_to_fp16(-2.5f); // → 0xC100 (49408 uint16_t)
```

**Memory in union at cfg offset:**
| Bytes | Field | Raw Value | Meaning |
|---|---|---|---|
| [0-1] | scale | 0x4248 (FP16 bits for 3.14) | IEEE 754 binary16 multiplier |
| [2-3] | offset | 0xC100 (FP16 bits for -2.5) | IEEE 754 binary16, sign bit set (0xC000 = -ve) |

#### Display Back to User (Getter Callbacks)

```cpp
// Scale getter (model_telemetry.cpp line 675):
return fp16_to_float(sensor->fp16.scale) * FP16_INTERNAL_MULTIPLIER
     = fp16_to_float(0x4248) * 100
     = 3.14 * 100 = 314   // DigitEdit shows "314" → displayed as "3.14"

// Offset getter (model_telemetry.cpp line 691):
return fp16_to_float(sensor->fp16.offset) * FP16_INTERNAL_MULTIPLIER
     = fp16_to_float(0xC100) * 100
     = -2.5 * 100 = -250   // DigitEdit shows "-250" → displayed as "-2.50"
```

#### Final Computation (`telemetry_sensors.cpp:721-725`)

```cpp
// Step 1: Decode scale from FP16 and multiply by raw value
float scaledValue = raw_value * fp16_to_float(sensor->fp16.scale);
// Example: 100 * fp16_to_float(0x4248) = 100 * 3.14 = 314.0

// Step 2: Decode offset from FP16 and add
float offsetVal = fp16_to_float(sensor->fp16.offset);
// Example: fp16_to_float(0xC100) = -2.5

// Step 3: Add and truncate to int32_t
value = (int32_t)(scaledValue + offsetVal);
// Example: (int32_t)(314.0 + (-2.5)) = 311

// Step 4: Apply onlyPositive clipping if set
if (value < 0 && onlyPositive) value = 0;
```

**Formula:** `result = (int32_t)(raw_value * fp16_to_float(scale) + fp16_to_float(offset))`

---

## Side-by-Side Comparison

| Aspect | Ratio Mode (useFp16=0) | FP16 Mode (useFp16=1) |
|---|---|---|
| **Scale stored as** | `uint16_t` integer (0-32768) | IEEE 754 binary16 bit pattern in `uint16_t` |
| **Offset stored as** | `int16_t` integer (signed) | IEEE 754 binary16 bit pattern in `uint16_t` (sign via FP16 sign bit) |
| **User-visible range** | ratio: 0-32768, offset: -32768 to +32768 | scale: 0.01-9999.99, offset: -9999.99 to +9999.99 |
| **DigitEdit getter** | Returns raw `custom.ratio` / `custom.offset` directly | Returns `fp16_to_float(field) * 100` (decodes FP16, then scales by 100 for display) |
| **DigitEdit setter** | Stores raw integer directly into union field | Calls `float_to_fp16(value / 100)` and stores FP16 bits into union field |
| **Computation** | `(ratio * raw + 122) / 255 + offset` — integer math | `(int32_t)(raw * fp16_to_float(scale) + fp16_to_float(offset))` — float→int |
| **Precision** | 15-bit integer ratio (exact, no rounding loss) | ~3 significant digits (FP16 inherent limitation — e.g. 99.99 round-trips as ~100.0) |

---

## Important Notes

### FP16 Precision Limitation
FP16 (IEEE 754 binary16) has only ~3 significant digits of precision. This means:
- 3.14 → FP16(3.14) ≈ 3.140625 (good precision for small values)
- 99.99 → FP16(99.99) ≈ 100.0 (lost precision — only 3 sig digits stored)
- 9999.99 → FP16(9999.99) ≈ 10000 (acceptable — still ~3 sig digits)

This is a fundamental limitation of half-precision float storage, not a bug. The range 0.01–9999.99 fits within FP16's maximum finite value (~65504), but precision degrades for larger values.

### Union Memory Footprint
Both modes use the same 4 bytes in the union:
- Bytes [0-1]: ratio or scale (always uint16_t storage)
- Bytes [2-3]: offset (int16_t or uint16_t storage depending on mode)
- The `useFp16` bit (spare1+1, one bit in the flags byte) selects which interpretation is active

### Mode Switching Behavior
When the user toggles `useFp16`:
- **Entering FP16 mode:** scale is reset to 0x3C00 (FP16 of 1.0 = neutral multiplier), offset reset to 0x0000 (FP16 of 0.0). Legacy ratio values are ignored.
- **Entering Ratio mode:** The FP16 bits in the union are interpreted as raw integers — this will produce garbage values, which is why the companion app should reset ratio/offset on mode change (currently this depends on the UI implementation).

---

## File Reference

| File | Role |
|---|---|
| `radio/src/datastructs_private.h` (lines 438-465) | Union definition with `custom` and `fp16` sub-structs |
| `radio/src/fp16.h` | IEEE 754 binary16 encode/decode functions + range constants |
| `radio/src/telemetry/telemetry_sensors.cpp` (lines 718-745) | `getValue()` — runtime scaling computation |
| `radio/src/gui/colorlcd/model/model_telemetry.cpp` (lines 672-700) | DigitEdit setup for FP16 scale/offset with encoding callbacks |
| `companion/src/shared/fp16spinbox.h/.cpp` | Fp16SpinBox widget for companion app with FP16 encoding |
| `companion/src/modeledit/telemetry.cpp` (lines 208-235) | UI show/hide logic for FP16 fields; `on_fp16ModeChanged()` reset |
| `companion/src/modeledit/telemetry_sensor.ui` | Qt UI form with Fp16SpinBox widgets for scale and offset |
