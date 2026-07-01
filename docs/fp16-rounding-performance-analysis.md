# FP16 Rounding in getValue() — Performance Analysis

## Decision

**Kept the `round2` approach** over integer-only alternative. See rationale below.

## Implementation

Two helpers added to `fp16.h`:

- `round2(float)` — rounds a float to 2 decimal places (×100, trunc, /100)
- `roundFloatToInt32(float)` — rounds to nearest int32, half-away-from-zero

Used in `TelemetrySensor::getValue()` (telemetry_sensors.cpp:721-726):
```cpp
float scale  = round2(fp16_to_float(fp16.scale));
float offset = round2(fp16_to_float(fp16.offset));
value = roundFloatToInt32(value * scale + offset);
```

Legacy path (`custom.ratio`, `custom.offset`) untouched — pure integer arithmetic as before.

## ARM Target Float Capabilities

| Target Family | MCU | FPU | ABI | Examples |
|---|---|---|---|---|
| STM32F2 | Cortex-M3 | **None** | soft-float | XLite, Taranis X7, TLite, TX12 |
| STM32F4 | Cortex-M4 | VFPv4, 16 singles | hard-float | T15Pro, T22, PL18, Horus |
| STM32H7 | Cortex-M7 | VFPv4, 16 singles | hard-float | TX16SMK3, TX15 |

## Operation Count Per Sensor Update

### Existing (baseline — already in code)

| Operation | Count | Type |
|---|---|---|
| `fp16_to_float(scale)` | 1 | mantissa/exponent decode → float |
| `fp16_to_float(offset)` | 1 | mantissa/exponent decode → float |
| `value * scale_f` | 1 | float multiply |
| `scaled + offset_f` | 1 | float add |
| `(int32_t)(result)` | 1 | truncate toward zero |

### Added by round2 approach

| Operation | Count | Type |
|---|---|---|
| `scale_f * 100.0f` | 2 | float multiply (×2 for scale+offset) |
| `f + 0.5f` (rounding bias) | 3 | float add |
| `(int32_t)` inside round2 | 2 | int cast from float |
| `/ 100.0f` | 2 | float divide |
| `value * round2_scale` | 0 | already exists, no change |
| `round2_scaled + round2_offset` | 0 | already exists, no change |
| `roundFloatToInt32(f + 0.5f)` | 1 | float add, 1 int cast |

**Total new: 6 float ops + 2 int casts**

### Cycle Estimates

**STM32F4/H7 (hard-float, VFPv4):**
- `VMUL.F32`: 1 cycle/pipelined
- `VADD.F32`: 1 cycle/pipelined
- `VMOV.F32→S`: 1-2 cycles
- `/ 100.0f`: either a `VRECPE+VMUL` sequence (3-5 cycles) or `__aeabi_fdiv` libcall (~20-30 cycles)
- **Total added: ~20-60 cycles** (negligible at 168-480 MHz)

**STM32F2 (soft-float, no FPU):**
- Every float op is an `__aeabi_*` soft-fpu libcall
- `fmul`: ~80-120 cycles
- `fadd`: ~50-80 cycles
- `fdiv`: ~200-300 cycles
- Cast float→int: ~100-150 cycles
- **Total added: ~1000-2000 cycles** (at 120 MHz clock, ~8-17 μs per sensor)
- Telemetry frame interval: ~16ms → overhead is <0.1%

## Integer-Only Alternative (Rejected)

**Idea:** Decode FP16 directly to `int32_t × 100`, avoid float entirely on the hot path:

```cpp
int32_t scale32 = fp16_to_int_scaled2(fp16.scale);  // e.g. 1.23 → 123
int32_t offset32 = fp16_to_int_scaled2(fp16.offset); // e.g. -2.50 → -250
value = (value * scale32 + offset32 * 100 + 50) / 100;
```

This would require implementing a new `fp16_to_int_scaled2()` that re-decodes the IEEE 754 half-precision mantissa/exponent into integer arithmetic, avoiding `float` entirely.

**Pros:**
- Eliminates all float operations on STM32F2 — significant savings on soft-float (~1000 cycles saved per sensor)
- More deterministic timing
- No `__aeabi_fdiv` dependency

**Cons:**
- Significantly more code — need to re-implement FP16 bit-field decoding in integer domain
- The mantissa is 10 bits, exponent is 5 bits — reconstructing `mantissa × 2^(exponent)` as integer × 100 is non-trivial (needs bit shifts specific to the exponent range)
- Only meaningful optimization on STM32F2 (no-FPU) targets; F4/H7 see no benefit
- Increased code complexity and maintenance burden

**Verdict:** Not worth it. The existing float overhead on STM32F2 is ~0.1% of a telemetry frame. The FP16→float decode was already there; `round2` adds a bounded, well-understood amount of work.

## Why round2 is Correct for "Get What You See"

The green FP16 feedback box shows parameters at 2 decimal places (PREC2):
```cpp
// model_telemetry.cpp:458-465
float fpFloat = fp16_to_float(fp16);
int rounded = (int)(fpFloat * 100 + 0.5f);
label->setText(formatNumberAsString(rounded, PREC2));  // shows e.g. "1.23"
```

By rounding scale/offset to 2 decimals **before** the multiply in `getValue()`, the computation uses exactly the values the user sees. Meanwhile `roundFloatToInt32` replaces the truncation cast, so the final result also rounds rather than truncates.

Example:
- User sets scale = 1.26, FP16 stores it as ~1.2598 → green box shows "1.26"
- `round2(1.2598)` → 1.26 (matches green box)
- raw value 3200 × 1.26 + 0.00 = 4032.00 → `roundFloatToInt32(4032.00)` → 4032
- Same computation as before in this case, but for fractional intermediates it rounds instead of truncating

## Realtime Preview — Matching Ratio Behavior (2025-07-01)

### Problem

Editing Ratio (legacy mode) reflected new scaled telemetry values immediately as digits changed.
Editing FP16 Scale/Offset only reflected after closing the DigitEdit widget.

### Root Cause 1: `clear()` blocking availability

The FP16 Scale setter (`model_telemetry.cpp:707`) and Offset setter (`model_telemetry.cpp:731`)
called `telemetryItems[index].clear()`, setting `timeout = UNAVAILABLE`. This caused
`checkEvents()` to display "N/A" rather than the last available cached value.
The Ratio setter (`model_telemetry.cpp:786`) never calls `clear()`, so the cached value persists.

**Fix:** Removed `telemetryItems[index].clear()` from both FP16 setters.
Files: `radio/src/gui/colorlcd/model/model_telemetry.cpp`

Note: other `clear()` calls in the same file remain (formula change, unit change, precision change,
FP16 mode toggle) because those structural changes genuinely invalidate the cached value.

### Root Cause 2: `_setValue` deferred until defocus

**NumberEdit** (used for Ratio) calls `_setValue` on every digit change, immediately persisting
the new value into `sensor->custom.ratio`. The next telemetry packet arrival scales with
the currently-edited parameter.

**DigitEdit** (used for FP16 Scale/Offset) only called `_setValue` on defocus/keyboard close
(`digitedit.cpp:67-68` and `digitedit.cpp:343`). While editing, the sensor retained the old
FP16 parameters, so incoming telemetry packets were scaled with stale values.

**Fix:** Added `_setValue(value)` call in the `DigitArea::onEvent` hot path after updating
`m_value` (`digitedit.cpp:233-235`), matching NumberEdit's per-digit persistence.
Also removed the now-redundant on-defocus `_setValue` call.

Files: `radio/src/gui/colorlcd/libui/digitedit.cpp`

### Net Effect

FP16 Scale/Offset editing now behaves identically to Ratio editing:
- Each digit change is immediately persisted into the sensor's FP16 fields
- The next telemetry packet arrival scales with the live value
- Without live telemetry, the last cached value persists (same as Ratio)
- The header `checkEvents()` refreshes every 200ms, picking up the re-scaled value
