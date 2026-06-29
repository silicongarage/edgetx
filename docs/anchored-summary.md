# Anchored Summary — FP16 Telemetry Scale/Offset + DigitEdit

## Goal
- Fix version display showing "pre-2.12.2-selfbuild" and implement FP16 telemetry scale feature with DigitEdit widget for cursor-based decimal digit entry

## Constraints & Preferences
- FP16 = 16-bit float, stored as uint16_t with scale + offset
- Union-based 4-byte custom field (zero EEPROM cost increase)
- Detection via spare bit (`useFp16`) in TelemetrySensor struct (defaults to 0 = legacy mode)
- FP16 Scale range: [0.01, 1000.00] (positive only)
- FP16 Offset range: [-1000.00, +1000.00] (allows negative values)
- Always use Ninja generator for builds (`-G Ninja`)
- Set `CMAKE_BUILD_PARALLEL_LEVEL=12` for maximum parallelism (physical cores)
- DigitEdit: cursor-based digit editing with colored background highlight, skips decimal point position
- DigitEdit keyboard shows `<-`/`->` instead of `<<`/`>>` to indicate cursor movement mode
- DigitEdit only used for Scale and Offset fields when in FP16 mode; all other fields remain NumberEdit
- No wrapping on <<>> at min/max cursor position

## Progress
### Done
- Created `radio/src/fp16.h` with FP16 encode/decode functions (`float_to_fp16()`, `fp16_to_float()`)
- Added FP16 range constants: `FP16_SCALE_MIN/MAX`, `FP16_OFFSET_MIN/MAX`, `FP16_DECIMALS=2`, `FP16_INTERNAL_MULTIPLIER=100`
- Modified `radio/src/datastructs_private.h`: added `useFp16:1` spare bit; converted custom union to legacy/fp16 sub-structs
- Updated `radio/src/telemetry/telemetry_sensors.cpp`: new `getValue()` logic for FP16 method
- Added TR_SCALE string to all 20 i18n language files
- Added PREC3 flag (0x40) to lcd_common.h and libopenui_defines.h
- Added P_SCALE enum entry in `radio/src/gui/colorlcd/model/model_telemetry.cpp`
- Added P_FP16MODE enum entry in `radio/src/gui/colorlcd/model/model_telemetry.cpp`
- Added P_FP16OFFSET enum entry in `radio/src/gui/colorlcd/model/model_telemetry.cpp`
- Added FP16 Mode toggle (ToggleSwitch) and Scale/Offset fields in `radio/src/gui/colorlcd/model/model_telemetry.cpp`
- Updated `radio/src/gui/colorlcd/model/model_telemetry_sensor.cpp`: FP16 mode UI integration
- Extended `numberedit.h/cpp` with FP16 cursor-based digit editing:
  - New fields: `decimals`, `cursorPos`, `fp16Mode`, `allowSign`
  - New methods: `setDecimals()`, `setFp16Mode()`, `getFp16Mode()`, `setCursor()`, `setAllowSign()`, `getCursorStep()`
  - NumberArea handles FP16 events: cursor movement with <<>>, digit editing with +/-, cursor highlighting via LV_PART_CURSOR
- Extended `keyboard_number.h/cpp` for FP16 mode:
  - Dynamic button map switch (<<>> → <-→) when fp16Mode=true
  - New methods: `cursorLeft()`, `cursorRight()`, `decDigit()`, `incDigit()`
  - Uses `(NumberEdit*)field` cast instead of `dynamic_cast` (firmware uses `-fno-rtti`)
- Deleted legacy `fp16scaleedit.h` and `fp16scaleedit.cpp` (LVGL spinbox approach removed)
- Fixed firmware build: replaced `dynamic_cast<NumberEdit*>()` with direct cast `(NumberEdit*)`
- Built TX16S firmware and simulator plugin with Ninja + parallel 12
- Built TX16SMK3 firmware (.bin + .uf2) and simulator plugin with Ninja + parallel 12
- Copied both `.dylib` files to `build/native/simulator.app/Contents/MacOS/`
- Saved firmware binaries to `/tmp/tx16s_firmware.bin`, `/tmp/tx16smk3_firmware.bin`, `/tmp/tx16smk3_firmware.uf2`
- Created `docs/edgetx-build-guide.md` with complete build instructions
- Updated AGENTS.md with Ninja + parallel build instructions, firmware constraints (-fno-rtti), TX16SMK3 no PCBREV note
- Created `docs/fp16-digitedit-implementation.md` with FP16 implementation details

### In Progress
- (none)

### Blocked
- (none)

## Key Decisions
- Version tag must be passed as both env var AND CMake cache variable (`EDGETX_VERSION_TAG=v2.12.2`)
- ARM_TOOLCHAIN_DIR must end with `/` (`/Applications/ArmGNUToolchain/14.2.rel1/arm-none-eabi/bin/`)
- Use Ninja generator instead of Makefiles for 2-3x faster parallel builds
- Set `CMAKE_BUILD_PARALLEL_LEVEL=12` for maximum core utilization
- FP16 internal representation uses ×100 multiplier (integer cents) for NumberEdit step mechanism
- DigitEdit cursor starts at ones place (-1), no wrapping at boundaries
- Scale field: `setAllowSign(false)` — +/- button is no-op
- Offset field: `setAllowSign(true)` — +/- button toggles sign, clamps to range
- Firmware build uses `-fno-rtti`, so `dynamic_cast` must not be used in shared code
- Build order: firmware first (ARM), then simulator plugins, then copy .dylib to app bundle
- TX16S: `-DPCB=X10 -DPCBREV=TX16S`, TX16SMK3: `-DPCB=TX16SMK3` (no PCBREV)

## Next Steps
- Test FP16 DigitEdit widget in simulator for Scale and Offset fields
- Verify cursor highlighting with colored background (LV_PART_CURSOR)
- Test keyboard button behavior: <-→ moves cursor, +/- changes digit at cursor position
- Verify MIN/DEF/MAX/+/- buttons preserve cursor position
- Test rollover cases (9.99 + 0.01, min/max clamping)
- Test negative offset values with +/- button

## Critical Context
- Simulator loads firmware via `.dylib` files in `build/native/simulator.app/Contents/MacOS/`
- Firmware version embedded at compile time via `stamp.h.in` template → `radio/src/stamp.h`
- Build process: firmware first (ARM toolchain), then simulator plugins, then copy .dylib to app
- FP16 formula: `result = raw_value × fp16_to_float(scale) + offset`
- Scale stored as uint16_t FP16, Offset stored as uint16_t FP16
- Legacy mode: RATIO/OFFSET are 16-bit int; FP16 mode: SCALE/OFFSET use fp16_to_float()
- Python venv with Pillow/jinja2 required for CMake configure (font/translation generation)
- HWDEFS_DIR uses absolute path (`CMAKE_SOURCE_DIR/boards/hw_defs`) for QRC generation

## Relevant Files
- `radio/src/fp16.h`: FP16 encode/decode functions + range constants
- `radio/src/datastructs_private.h`: TelemetrySensor struct with useFp16 bit
- `radio/src/telemetry/telemetry_sensors.cpp`: getValue() logic for FP16
- `radio/src/gui/colorlcd/libui/numberedit.h/cpp`: Extended with FP16 cursor-based digit editing
- `radio/src/gui/colorlcd/libui/keyboard_number.h/cpp`: Extended with FP16 button behavior
- `radio/src/gui/colorlcd/model/model_telemetry.cpp`: FP16 Scale/Offset fields using NumberEdit
- `radio/src/gui/colorlcd/model/model_telemetry_sensor.cpp`: FP16 mode UI integration
- `docs/edgetx-build-guide.md`: Complete build instructions (new)
- `docs/fp16-digitedit-implementation.md`: FP16 implementation details (new)
- `/tmp/tx16s_firmware.bin`, `/tmp/tx16smk3_firmware.bin`, `/tmp/tx16smk3_firmware.uf2`: Built firmware
- `build/native/simulator.app/Contents/MacOS/*.dylib`: Simulator plugins (copied)
- `CMakeLists.txt:15-17`: EDGETX_VERSION_TAG check (supports env var and cache variable)
