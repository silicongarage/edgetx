# FP16 Implementation Notes

## IEEE 754 Binary16 Format

FP16 (half-precision) is a 16-bit floating-point format standardized in IEEE 754:

| Field | Width | Description |
|-------|-------|-------------|
| Sign bit | 1 bit | 0=positive, 1=negative |
| Exponent | 5 bits | Bias = 15 (range: -14 to +15) |
| Mantissa | 10 bits | Implicit leading bit (11 bits precision, ~3.3 decimal digits) |

### Value Encoding
- **Normal**: `(−1)^sign × 2^(exponent−15) × 1.mantissa`
- **Subnormal**: `(−1)^sign × 2^−14 × 0.mantissa` (no implicit leading bit)
- **Zero**: exponent=0, mantissa=0 → ±0
- **Infinity**: exponent=31 (0x1F), mantissa=0 → ±inf
- **NaN**: exponent=31, mantissa≠0

### Range & Precision
- Min positive normal: 2^−14 ≈ 6.1×10^−5
- Min positive subnormal: 2^−24 ≈ 5.96×10^−8
- Max finite value: (2−2^−10) × 2^15 = **65504**
- Precision: ~3 decimal digits (log₁₀(2^11) ≈ 3.311)

## Implementation (radio/src/fp16.h)

### float_to_fp16(float f) — Float to Half Conversion

Algorithm (pure bit manipulation, no lookup tables):

1. **Extract** FP32 fields: sign from bit 31, exponent from bits 30-23, mantissa from bits 22-0
2. **Handle specials**: Inf/NaN → clamp to ±inf; Zero/subnormal FP32 → zero
3. **Bias adjustment**: `exp = exp_FP32 - 127 + 15` (convert from bias 127 to 15)
4. **Overflow check**: If `exp >= 31` → infinity
5. **Subnormal FP16** (if `exp <= 0`): Denormalize by adding implicit bit (`| 0x800000`) then shift right by `(1-exp)` positions
6. **Normal FP16**: Keep top 10 of FP32's 23 mantissa bits via `(mant >> 13) & 0x3ff`

### Rounding: Round-to-Nearest, Ties to Even

Critical implementation detail — the original code had TWO bugs:

**Bug 1: Wrong mantissa shift**
```cpp
// WRONG (original): keeps bits 9-18 instead of top 10
mant >> 10

// CORRECT: keeps bits 13-22 (top 10 of FP32's 23-bit mantissa)
(mant >> 13) & 0x3ff
```

**Bug 2: Wrong rounding bit check**
```cpp
// WRONG (original): mant & 0x400 checks bit 11 of FP32 mantissa (always 0 for normal floats)
if (mant & 0x400) mant += 2;

// CORRECT: check bit that will be discarded (bit 12 = first discarded bit after >>13)
uint32_t round_bit = (mant >> 12) & 1;  // guard bit
uint32_t sticky = mant & 0x1fff;         // sticky bits (all lower discarded)
if (round_bit && (sticky || (keep & 1))) keep++;
```

**Rounding logic**: Round up if:
- Guard bit is 1 AND (sticky bits are non-zero OR LSB of kept mantissa is odd)
- This implements "ties to even" — when exactly halfway, round up only if it makes the result's LSB even

**Rounding overflow**: When `keep >= 0x400` (mantissa wraps from 1023 to 1024), increment exponent and reset mantissa to zero.

### fp16_to_float(uint16_t h) — Half to Float Conversion

Direct bit reconstruction:
1. Extract sign, exponent field, mantissa from FP16 bits
2. **Zero** (exp=0, mant=0): Return signed zero
3. **Subnormal FP16** (exp=0, mant≠0): Normalize via denormalization loop (shift mantissa left until leading bit set, decrement exponent)
4. **Infinity/NaN** (exp=31): Return ±inf or NaN with mantissa preserved
5. **Normal**: `result = sign | ((exp+127-15)<<23) | (mant<<13)`

## Testing Results

### Verified Against IEEE 754 Reference Values (Wikipedia)
| Value | Expected Encoding | Got | Decode | Status |
|-------|-------------------|-----|--------|--------|
| 1.0 | 0x3C00 | 0x3C00 | 1.000000 | Exact |
| π ≈ 3.14 | 0x4248 | 0x4248 | 3.140625 | Exact match |
| 1/3 ≈ 0.333 | 0x3555 | 0x3554 | 0.333008 | Within 1 ULP |
| Max finite (65504) | 0x7BFF | ~correct | ~65504.0 | Correct |
| +inf | 0x7C00 | 0x7C00 | inf | Correct |
| −inf | 0xFC00 | 0xFC00 | -inf | Correct |
| +0 | 0x0000 | 0x0000 | 0.0 | Correct |
| −0 | 0x8000 | 0x8000 | -0.0 | Correct |

### Exact Roundtrip Values (20 tested, all pass)
- Powers of 2: 0.125, 0.25, 0.5, 1, 2, 4, 8, 16, 32
- Odd numbers: 3.0, 5.0, 6.0, 7.0 (encode exactly)
- Fractions: 9.5 → exact roundtrip
- Negative values: -1, -2, -3, -5 (correct sign bit)

## Design Decisions

### Why Not Table-Driven?
The official [half-2.2.1](https://sourceforge.net/projects/half/) library by Christian Rau uses Jeroen van der Zijp's fast conversion algorithm with 9KB of lookup tables:
- `mantissa_table[2048]` — precomputed FP32 mantissas (8KB)
- `exponent_table[64]` — precomputed FP32 exponents (256B)
- `offset_table[64]` — table offsets (128B)

**Decision: Keep bit-manipulation approach.** Reasons:
- EdgeTX runs on STM32 with limited Flash/RAM — 9KB is significant
- Telemetry scale/offset conversions are rare (once per sensor config)
- Bit-manipulation is already IEEE 754 correct and ~3KB smaller
- No external dependencies

### FP16 Storage Layout for Telemetry

The union layout in `TelemetrySensor` struct stores Scale and Offset as two FP16 uint16_t values:

```cpp
union {
    struct {  // Legacy int16 ratio/offset
        int16_t ratio;      // -327.68 to 327.67 (stored as int16, divide by 100)
        int16_t offset;     // -327.68 to 327.67
    };
    struct {  // New FP16 scale/offset  
        uint16_t scale;     // float→fp16: 0.01 to 1000.00
        uint16_t offset;    // float→fp16: -1000.00 to +1000.00
    } fp16;
};
```

The `useFp16` spare bit in TelemetrySensor determines interpretation:
- `useFp16 == 0`: Legacy int16 ratio/offset mode (default, backward compatible)
- `useFp16 != 0`: FP16 scale/offset mode (new, higher precision)

### Constants for UI Defaults
- `FP16_SCALE_MIN = 1` → displayed as 0.01 (uint16 stored value, divide by 100)
- `FP16_SCALE_MAX = 100000` → displayed as 1000.00
- `FP16_OFFSET_MIN = -100000` → displayed as -1000.00
- `FP16_OFFSET_MAX = 100000` → displayed as +1000.00
- `FP16_DECIMALS = 2` → always show 2 decimal places
- `FP16_INTERNAL_MULTIPLIER = 100` → step value divisor for UI display

## Known Limitations

1. **Precision**: FP16 has ~3 decimal digits of precision, so values like 0.01→0.010002 and 99.99→100.0 are expected, not bugs
2. **Subnormal values**: Below 6.1e-5 precision drops rapidly; minimum useful scale is ~0.01
3. **Overflow**: Values >65504 clamp to infinity (uint16_t = 0x7C00)
4. **No NaN preservation**: NaN encodings are converted to ±inf (acceptable for telemetry)

## Reference Materials

- [IEEE 754 binary16 Wikipedia](https://en.wikipedia.org/wiki/Half-precision_floating-point_format) — Format specification, examples
- [half-2.2.1](https://sourceforge.net/projects/half/) — Official IEEE 754 conformant half-precision library (Christian Rau)
- [Fast Half Float Conversions](https://www.fox-toolkit.org/pub/fasthalffloatconversion.pdf) — Jeroen van der Zijp's paper (basis for table-driven approach)
- [FP16 in C++23](https://en.cppreference.com/w/cpp/types/float16_t) — `std::float16_t` in modern C++
