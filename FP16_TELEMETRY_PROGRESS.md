# FP16 Telemetry Scale Feature Progress

## Goal
Add FP16 (half-precision float) scale + offset method for telemetry sensor value scaling as an alternative to the legacy ratio/offset method.

## Constraints & Preferences
- FP16 = 16-bit floating point, original values stored as 16-bit integers
- Use union for the 4-byte sensor custom field (zero EEPROM cost increase)
- Detection via spare bit (`useFp16`) in TelemetrySensor struct
- UI: "FP16 Mode" checkbox below Precision field toggles between Ratio and Scale entry modes
- Scale must use LVGL spinbox with 2 decimal places (e.g., "1.00", "1.50")
- Default scale value is 1.00 (stored as uint16_t FP16)
- Always touch simulator.app after building for correct timestamp
- Use maximum cores when building (`--parallel $(sysctl -n hw.ncpu)`)

## Progress
### Done
- Created `radio/src/fp16.h` with FP16 encode/decode functions (`float_to_fp16()`, `fp16_to_float()`)
- Modified `radio/src/datastructs_private.h`: added `useFp16:1` spare bit; converted custom union to legacy/fp16 sub-structs
- Updated `radio/src/telemetry/telemetry_sensors.cpp`: new `getValue()` logic for FP16 method
- Added TR_SCALE string to all 20 i18n language files
- Added PREC3 flag (0x40) to lcd_common.h and libopenui_defines.h
- Added P_SCALE enum entry in `radio/src/gui/colorlcd/libui/libopenui_defines.h`
- Added FP16 mode support to 128x64 and 212x64 telemetry sensor screens
- Added P_FP16MODE enum entry and ToggleSwitch checkbox in `radio/src/gui/colorlcd/model/model_telemetry.cpp`
- Created `radio/src/gui/colorlcd/libui/fp16scaleedit.h/cpp` - Fp16ScaleEdit widget using LVGL spinbox with 2 decimal places
- Updated `radio/src/gui/colorlcd/model/model_telemetry.cpp`: FP16 Mode toggle + Scale field using Fp16ScaleEdit
- Added FP16 Mode checkbox and Scale field to companion app UI (telemetry_sensor.ui)
- Added TR_FP16MODE string to all language files, string_list.h, and sim_string_list.h
- Copied WASM simulator libraries to /opt/homebrew/Resources/ for Qt PrefixPath resolution

### In Progress
- FP16 Mode feature fully working in Radio Simulator (TX16S target) with LVGL spinbox for Scale field

### Blocked
- (none)

## Key Decisions
- Union-based 4-byte custom field: `legacy.ratio`/`offset` vs `fp16.scale`/`offset`, zero EEPROM cost
- Detection via `useFp16` spare bit in TelemetrySensor struct (defaults to 0 = legacy mode)
- FP16 formula: `result = raw_value × fp16_to_float(scale) + offset`
- Scale displayed with 2 decimal places (e.g., "1.00" = 1.00×), stored as uint16_t FP16
- Ratio displays as percentage: `(ratio × 1000) / 255` with PREC1 format
- WASM libraries must be in `/opt/homebrew/Resources/` (Qt's PrefixPath + /Resources on macOS)
- Code signing required for all Homebrew dependencies (Qt, SDL2/3, ICU, glib, etc.)
- TX16S target uses X10 PCB + PCBREV=TX16S configuration (not TX16SMK3)
- HWDEFs must include tx16s.json for simulator to load TX16S board profile

## Next Steps
- Commit changes on telemetry-fp16-scale-clean branch (based on v2.12.2)
- Test FP16 Mode feature with actual hardware (TX16S or TX16SMK3)
- Verify telemetry value scaling with FP16 method works end-to-end

## Critical Context
- Error: `SIGKILL (Code Signature Invalid)` — fixed by signing all Homebrew libraries
- Error: `ERROR: No simulator libraries available` — WASM files must be in `/opt/homebrew/Resources/`, not app bundle
- TX16S simulator requires: `cmake --preset simu -DCMAKE_BUILD_TYPE=Release -DPCB=X10 -DPCBREV=TX16S`
- TX16S simulator dylib: `build/simu/libedgetx-tx16s-simulator.dylib` → copy to app bundle
- HWDEFs generation: `python3 companion/util/generate_hwdefs_qrc.py -d radio/src/boards -t companion/src/hwdefs.qrc.in -p HWDEF_JSON_LIST -o build/simu/companion/src/hwdefs.qrc`
- Build command: `cmake --build build/simu --target edgetx-tx16s-simulator --parallel $(sysctl -n hw.ncpu)`
- Touch command: `touch ./build/simu/simulator.app`

## Relevant Files
- `radio/src/fp16.h`: FP16 encode/decode utilities (new)
- `radio/src/datastructs_private.h`: TelemetrySensor struct with useFp16 bit and custom union
- `radio/src/telemetry/telemetry_sensors.cpp`: getValue() with FP16 method
- `radio/src/gui/colorlcd/model/model_telemetry.cpp`: Color LCD edit popup with P_SCALE and P_FP16MODE
- `radio/src/gui/colorlcd/libui/fp16scaleedit.h`: Fp16ScaleEdit widget header (new)
- `radio/src/gui/colorlcd/libui/fp16scaleedit.cpp`: Fp16ScaleEdit widget using LVGL spinbox (new)
- `radio/src/gui/128x64/model_telemetry_sensor.cpp`: FP16 scale edit for 128x64 screens
- `radio/src/gui/212x64/model_telemetry_sensor.cpp`: FP16 scale edit for 212x64 screens
- `radio/src/gui/common/stdlcd/lcd_common.h`: PREC3 flag definition
- `radio/src/gui/colorlcd/libui/libopenui_defines.h`: PREC3 flag definition
- `radio/src/translations/i18n/*.h`: TR_SCALE and TR_FP16MODE strings (20 files)
- `radio/src/translations/string_list.h`: STR(FP16MODE) and STR(SCALE)
- `radio/src/translations/sim_string_list.h`: STR_FP16MODE and STR_SCALE defines
- `companion/src/modeledit/telemetry_sensor.ui`: Added fp16Mode checkbox and scale spinbox widgets
- `companion/src/modeledit/telemetry.cpp`: Companion app FP16 checkbox and scale field wiring
- `build/simu/simulator.app`: Built simulator bundle (touch after each build)
- `/opt/homebrew/Resources/edgetx-tx16s-simulator.wasm`: WASM library for TX16S firmware
- `/opt/homebrew/Resources/edgetx-tx16smk3-simulator.wasm`: WASM library for TX16SMK3 firmware
