# FP16 Telemetry Scaling Implementation — Complete

## Summary
Implemented full FP16 (IEEE 754 binary16) telemetry sensor scaling for both firmware and companion app, replacing the legacy ratio/offset integer-based approach with floating-point scale+offset.

## Changes Made (All Files)

### Firmware
1. **`radio/src/fp16.h`** — Updated FP16 constants:
   - `FP16_SCALE_MAX`: 100000 → **999999** (displayed as 9999.99)
   - `FP16_OFFSET_MAX`: 100000 → **999999** (displayed as ±9999.99)
   - Added precision warning comment (~3 significant digits due to FP16 format)

2. **`radio/src/datastructs_private.h:445-448`** — Updated union in TelemetrySensor:
   - `fp16.offset`: changed from `int16_t` → **`uint16_t`** (signed FP16 encoded)
   - Added comments clarifying stored as uint16_t

3. **`radio/src/telemetry/telemetry_sensors.cpp:721-725`** — Fixed getValue():
   - Added `fp16_to_float(fp16.offset)` decode for offset value
   - Previously added: `#include "fp16.h"` was already present

4. **`radio/src/gui/colorlcd/libui/digitedit.h`** — NEW FILE:
   - DigitEdit widget header for FP16 cursor-based digit editing
   - Inherits TextButton, has edit member (DigitArea pointer)

5. **`radio/src/gui/colorlcd/libui/digitedit.cpp`** — NEW FILE:
   - DigitEdit implementation with inner DigitArea class
   - Handles cursor-based digit editing (-1=ones, -2=tenths, -3=hundredths)
   - Uses FP16_INTERNAL_MULTIPLIER (100) for display conversion

### Companion App
6. **`companion/src/firmwares/sensordata.h:180`** — Added `fp16Offset` field:
   - New `unsigned int fp16Offset;` for storing FP16-encoded offset

7. **`companion/src/shared/fp16.h`** — NEW FILE:
   - Copy of radio fp16.h with float_to_fp16() / fp16_to_float() functions
   - Same range constants (updated to 999999)

8. **`companion/src/shared/fp16spinbox.h`** — NEW FILE:
   - Fp16SpinBox widget header (QDoubleSpinBox + AutoWidget)
   - Handles FP16 encoding/decoding in callbacks

9. **`companion/src/shared/fp16spinbox.cpp`** — NEW FILE:
   - Fp16SpinBox implementation
   - Encodes float → FP16 uint16_t on user input
   - Decodes FP16 uint16_t → float on display update

10. **`companion/src/shared/autowidgets.h:25`** — Added Fp16SpinBox include

11. **`companion/src/shared/CMakeLists.txt:35`** — Added fp16spinbox to NAMES list

12. **`companion/src/modeledit/telemetry.h:78`** — Added `on_fp16ModeChanged()` slot

13. **`companion/src/modeledit/telemetry.cpp`** — Multiple updates:
    - Line 118-120: Bind `fp16Offset` field to `sensor.fp16Offset`
    - Line 213-220: Show/hide both SCALE and OFFSET when FP16 active/inactive
    - Lines 295-303: `on_fp16ModeChanged()` resets scale=0x3C00 (FP16 of 1.0), offset=0 on mode change

14. **`companion/src/modeledit/telemetry_sensor.ui:428-450`** — UI form updates:
    - Changed `scale` widget class from AutoDoubleSpinBox → **Fp16SpinBox**
    - Added `fp16OffsetLabel` and `fp16Offset` (Fp16SpinBox) fields

### Documentation
15. **`docs/fp16-storage-and-computation.md`** — NEW FILE:
    - Complete explanation of union storage for both modes
    - Data flow from user input → storage → final scaled value
    - Side-by-side comparison table
    - File reference list

## Key Design Decisions

### Storage Format
| Mode | Scale Field | Offset Field | Stored Type | Display Range |
|------|-------------|--------------|-------------|---------------|
| Ratio (useFp16=0) | `custom.ratio` | `custom.offset` | uint16_t / int16_t | 0-32768 / ±32767 |
| FP16 (useFp16=1) | `fp16.scale` | `fp16.offset` | uint16_t (FP16 bits) | 0.01-9999.99 / ±9999.99 |

### Computation
- **Ratio mode**: `result = (ratio * raw + 122) / 255 + offset` (integer math)
- **FP16 mode**: `result = (int32_t)(raw * fp16_to_float(scale) + fp16_to_float(offset))` (float→int)

### FP16 Precision Note
FP16 has ~3 significant digits. Values like 99.99 round-trip as ~100.0, and 3.14 rounds to 3.140625. This is a fundamental limitation, not a bug.

## Build Verification
- **Radio firmware**: Builds successfully (radiolib_native target)
- **Companion app**: Builds successfully (companion.app, 100% completion)
- **Simulator plugin**: libedgetx-tx16smk3-simulator.dylib included in bundle

### Build Commands Used
```bash
# Configure (with max parallel)
cmake --preset simu -DPCB=TX16SMK3

# Build (with maximum parallel cores)
cmake --build . --parallel 12

# Launch simulator (plugin already in bundle)
open /Users/buster/Documents/GitHub/edgetx/build/simu/simulator.app

# Launch companion
open /Users/buster/Documents/GitHub/edgetx/build/simu/companion.app
```

## Testing Status
- [ ] Simulator: Verify FP16 scale/offset fields display and edit correctly
- [ ] Companion: Open sensor edit panel, toggle FP16 mode, verify SCALE/OFFSET fields
- [ ] Real telemetry: Verify sensor values scale correctly with FP16 parameters

## Known Issues / Follow-ups
- DigitEdit widget needs runtime testing (pointer click vs encoder behavior)
- Fp16SpinBox in companion needs display range verification with actual FP16 values
- Mode switching (FP16↔Ratio) should reset fields cleanly — partially implemented in companion
