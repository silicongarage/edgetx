# Telemetry Output Precision Bug Analysis

## Problem

Telemetry sensor output values are rounded to the wrong number of decimal places when scaling is applied. The incoming sensor precision is being used for output precision calculations instead of the sensor's configured Precision parameter.

**Example:**
- Raw sensor data: 116.60 (incoming prec=2, internal value 11660)
- Scale: 0.10
- Expected output: 11.66 (sensor prec=2) or 11.7 (sensor prec=1)
- Actual output: 11.70 even when sensor prec=2 — precision is lost

This affects both FP16 Scale and legacy Ratio modes, indicating a long-standing bug in `TelemetrySensor::getValue()`.

## Root Cause

In `telemetry_sensors.cpp:718-747`, the scaling operations work on the raw integer value at the incoming precision level. Precision conversion to the sensor's configured precision happens AFTER scaling, causing truncation of the scaled value.

**Current flow:**
1. Raw value arrives at incoming `prec` (e.g., 11660 at prec=2 = 116.60)
2. Scaling applies to raw integer: `11660 * 0.10 = 1166` (still at incoming prec=2)
3. Precision conversion: if `prec != this->prec`, truncate via `convertTelemetryValue`
4. If sensor prec=1: 1166/10 = 116 (meaning 11.6, losing the .06)

**Why this is wrong:**
- Incoming `prec` should ONLY be used to interpret the raw integer correctly
- Scaling should operate at the sensor's configured precision (`this->prec`)
- Output precision should be determined solely by `this->prec`, never by incoming `prec`

## Correct Approach

1. Convert raw value from incoming `prec` to sensor's `this->prec` FIRST
2. Apply scaling/offset at the sensor's precision level
3. Output is already at sensor's precision — no further precision conversion needed

**Example with fix (sensor prec=1):**
- Raw: 11660 at incoming prec=2, sensor `this->prec`=1
- Convert first: 11660/10 = 1166 (at prec=1, meaning 116.6)
- Scale: `roundFloatToInt32(1166 * 0.10 + 0) = 117`
- Output: 117 at prec=1 = 11.7 ✓

**Example with fix (sensor prec=2):**
- Raw: 11660 at incoming prec=2, sensor `this->prec`=2
- No conversion needed (prec matches)
- Scale: `roundFloatToInt32(11660 * 0.10 + 0) = 1166`
- Output: 1166 at prec=2 = 11.66 ✓

## Fix Location

File: `radio/src/telemetry/telemetry_sensors.cpp`
Function: `TelemetrySensor::getValue()` (lines 718-747)

## Implementation

Move precision conversion to BEFORE scaling block:

```cpp
int32_t TelemetrySensor::getValue(int32_t value, uint8_t unit, uint8_t prec) const
{
  // Convert from incoming precision to sensor's precision BEFORE scaling
  if (prec != this->prec) {
    if (prec < this->prec)
      value *= power10[this->prec - prec];  // upscale
    else
      value /= power10[prec - this->prec];  // downscale
  }

  if (type == TELEM_TYPE_CUSTOM) {
    if (useFp16 && fp16.scale) {
      float scale = round2(fp16_to_float(fp16.scale));
      float offset = round2(fp16_to_float(fp16.offset));
      value = roundFloatToInt32(value * scale + offset);
    } else if (custom.ratio) {
      value = (custom.ratio * value + 122) / 255;
      value += custom.offset;
    } else {
      value += custom.offset;
    }
    // ... onlyPositive clamp
  }

  // Unit conversion only (no precision conversion needed - already at this->prec)
  if (unit != this->unit) {
    value = convertTelemetryValue(value, unit, this->prec, this->unit, this->prec);
  }

  return value;
}
```

## Impact

- Fixes FP16 Scale output precision
- Fixes legacy Ratio output precision
- Affects all telemetry protocols (FrSky, HOTT, Hitec, etc.)
- No changes needed to protocol handlers — fix is centralized in `getValue()`
