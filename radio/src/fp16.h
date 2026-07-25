/*
 * Copyright (C) EdgeTX
 *
 * Half-precision floating point (IEEE 754 binary16) conversion utilities.
 * 
 * FP16 layout: 1 sign bit, 5 exponent bits (bias 15), 10 mantissa bits
 * Range: ~6.1e-5 to 65504, precision ~3 decimal digits
 */

#pragma once

// Round a float to FP16_DECIMALS decimal places (matching UI display precision)
// Aligns computation with the values shown in the green FP16 feedback box
static inline float round3(float f)
{
  return (float)((int32_t)(f * 1000.0f + (f >= 0 ? 0.5f : -0.5f))) / 1000.0f;
}

// Round a float toward the nearest int32_t (round-half-away-from-zero)
// Used for the final int32_t cast so the result matches what the user sees
static inline int32_t roundFloatToInt32(float f)
{
  return (int32_t)(f + (f >= 0 ? 0.5f : -0.5f));
}

#include <stdint.h>

// Encode a float to FP16 (stored as uint16_t)
static inline uint16_t float_to_fp16(float f)
{
  union { float f; uint32_t u; } u = { f };

  int32_t sign = (u.u >> 16) & 0x8000;
  int32_t exp = (u.u >> 23) & 0xff;
  int32_t mant = u.u & 0x7fffff;

  // Handle special cases
  if (exp == 255) {
    // Inf or NaN: preserve sign and mantissa
    return (uint16_t)(sign | 0x7c00 | (mant ? 1 : 0));
  }

  if (exp == 0) {
    // Zero or subnormal: return zero
    return (uint16_t)sign;
  }

  // Normal number: adjust exponent bias (127 -> 15) and shift mantissa
  exp = exp - 127 + 15;

  // Check for overflow
  if (exp >= 31) {
    return (uint16_t)(sign | 0x7c00); // Infinity
  }

  if (exp <= 0) {
    // Subnormal FP16 or zero: denormalize and shift to get mantissa bits
    uint32_t man = (mant | 0x800000) >> (1 - exp);
    if (man & 0x400) man += 2; // Round to nearest for subnormal
    return (uint16_t)(sign | (man >> 10));
  }

  // Normal case: keep top 10 bits of FP32's 23-bit mantissa (shift right by 13)
  uint32_t keep = (mant >> 13) & 0x3ff;       // bits 13-22 -> positions 0-9
  uint32_t round_bit = (mant >> 12) & 1;       // first discarded bit
  uint32_t sticky = mant & 0x1fff;             // remaining discarded bits

  // Round to nearest, ties to even
  if (round_bit && (sticky || (keep & 1))) {
    keep++; // Round up on tie-break or non-zero remainder
  }

  // Rounding overflow: mantissa wrapped from 0x3FF to 0x400
  if (keep >= 0x400) {
    exp++;       // Increment exponent
    keep = 0;    // Mantissa resets to zero
  }

  return (uint16_t)(sign | ((uint32_t)exp << 10) | keep);
}

// Decode an FP16 (stored as uint16_t) to float
static inline float fp16_to_float(uint16_t h)
{
  int32_t sign = (h & 0x8000) << 16;
  int32_t exp = (h >> 10) & 0x1f;
  int32_t mant = h & 0x3ff;

  union { float f; uint32_t u; } result;

  if (exp == 0) {
    if (mant == 0) {
      // Zero
      result.u = sign;
    } else {
      // Subnormal: convert to normal FP32
      exp = 1;
      while ((mant & 0x400) == 0) {
        mant <<= 1;
        exp--;
      }
      mant &= 0x3ff;
      result.u = sign | ((exp + (127 - 15)) << 23) | (mant << 13);
    }
  } else if (exp == 31) {
    // Inf or NaN
    result.u = sign | 0x7f800000 | (mant ? mant << 13 : 0);
  } else {
    // Normal number
    result.u = sign | ((exp + (127 - 15)) << 23) | (mant << 13);
  }

  return result.f;
}

// FP16 field ranges and display configuration — change these to update all UI defaults in one place
// Note: FP16 has ~3 significant digits precision, so e.g. 99.99 may round-trip as ~100.00

constexpr int32_t FP16_SCALE_MIN = 0;          // displayed: +0.000
constexpr int32_t FP16_SCALE_MAX = 999999;     // displayed: 999.999
constexpr int32_t FP16_OFFSET_MIN = -999999;   // displayed: -999.999
constexpr int32_t FP16_OFFSET_MAX = 999999;    // displayed: +999.999
constexpr int32_t FP16_DECIMALS = 3;           // always 3 decimal places
constexpr int32_t FP16_INTERNAL_MULTIPLIER = 1000; // step value divisor for internal int representation
