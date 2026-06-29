# EdgeTX Build Guide — macOS (Ninja + Parallel)

## Quick Reference

```bash
# Prerequisites
brew install qt@6 sdl cmake ninja
arm-none-eabi toolchain: /Applications/ArmGNUToolchain/14.2.rel1/arm-none-eabi/bin/

# Python deps (required for CMake configure)
uv venv --python 3.14 && source .venv/bin/activate
uv pip install Pillow clang lz4 jinja2

# Build TX16S firmware + simulator plugin
export CMAKE_BUILD_PARALLEL_LEVEL=12
rm -rf build && mkdir build && cd build
cmake -G Ninja -DPCB=X10 -DPCBREV=TX16S \
  -DCMAKE_BUILD_TYPE=Release \
  -DEDGETX_VERSION_TAG=v2.12.2 \
  -DARM_TOOLCHAIN_DIR=/Applications/ArmGNUToolchain/14.2.rel1/arm-none-eabi/bin/ \
  -Wno-dev /Users/buster/Documents/GitHub/edgetx
cmake --build . --target arm-none-eabi-configure firmware libsimulator --parallel 12

# Build TX16SMK3 firmware + simulator plugin
rm -rf build/arm-none-eabi build/native
cmake -G Ninja -DPCB=TX16SMK3 \
  -DCMAKE_BUILD_TYPE=Release \
  -DEDGETX_VERSION_TAG=v2.12.2 \
  -DARM_TOOLCHAIN_DIR=/Applications/ArmGNUToolchain/14.2.rel1/arm-none-eabi/bin/ \
  -Wno-dev /Users/buster/Documents/GitHub/edgetx
cmake --build . --target arm-none-eabi-configure firmware libsimulator --parallel 12

# Copy simulator plugins to app
cp build/native/plugins/libedgetx-*.dylib build/native/simulator.app/Contents/MacOS/
open build/native/simulator.app

# Flash firmware (UF2 mode — drag & drop)
cp build/arm-none-eabi/firmware.uf2 /Volumes/RADIO/

# Flash firmware (DFU mode)
./tools/arm-none-eabi-flash.sh build/arm-none-eabi/firmware.bin
```

## Build Order & Rules

1. **Firmware BEFORE simulator** — simulator plugins depend on native build which shares stamp.h
2. **Ninja generator** for fast parallel builds (not Makefiles)
3. **CMAKE_BUILD_PARALLEL_LEVEL=12** (physical cores on this machine)
4. **EDGETX_VERSION_TAG** must be passed as both env var AND cmake cache variable
5. **ARM_TOOLCHAIN_DIR** must end with `/` or toolchain detection fails

## PCB Target Flags

| Target | CMake flags |
|--------|-------------|
| RadioMaster TX16S | `-DPCB=X10 -DPCBREV=TX16S` |
| RadioMaster TX16S Mk3 | `-DPCB=TX16SMK3` (no PCBREV) |
| Taranis QX7 (XLITE) | `-DPCB=XLITE` |
| Taranis X9D+ | `-DPCB=X9D+` |
| FlySky NV14 | `-DPCB=PL18 -DPCBREV=NV14` |
| Jumper T15 | `-DPCB=X10 -DPCBREV=T15` |
| Taranis X9E | `-DPCB=X9E` or `-DPCB=X9E -DSTICKS=HORUS` |

## Version Tagging

```bash
# Release build (clean version string)
-DVERSION_TAG=v2.12.2

# Self-built development (shows "-selfbuild" suffix)
# Default: VERSION_TAG not set, shows "pre-2.12.2-selfbuild"

# PR builds
export EDGETX_VERSION_SUFFIX=PR1234  # shows "pre-2.12.2-PR1234"

# Branch builds
export EDGETX_VERSION_SUFFIX=main    # shows "pre-2.12.2-main"
```

Version strings are controlled by env vars and cmake cache:
- `EDGETX_VERSION_TAG` — full version (e.g., "v2.12.2")
- `EDGETX_VERSION_PREFIX` — prefix (default: "pre-")
- `EDGETX_VERSION_SUFFIX` — suffix (default: "-selfbuild")

## Simulator Plugin Deployment

Simulator plugins (.dylib) must be copied to the app bundle:

```bash
# After building libsimulator target
cp build/native/plugins/libedgetx-tx16s-simulator.dylib \
   build/native/simulator.app/Contents/MacOS/
cp build/native/plugins/libedgetx-tx16smk3-simulator.dylib \
   build/native/simulator.app/Contents/MacOS/

# Launch simulator
open build/native/simulator.app
```

The .dylib files are generated in `build/native/plugins/` and the simulator app is at `build/native/simulator.app`.

## Firmware Output Locations

| Target | .bin | .uf2 |
|--------|------|------|
| TX16S | `build/arm-none-eabi/firmware.bin` | *(none, use .bin)* |
| TX16SMK3 | `build/arm-none-eabi/firmware.bin` | `build/arm-none-eabi/firmware.uf2` |

## Common Issues

### Generator mismatch error
```
Error: generator : Ninja
Does not match the generator used previously: Unix Makefiles
```
**Fix:** `rm -rf build/*` before switching generators.

### ARM_TOOLCHAIN_DIR missing trailing slash
```
CMake Error: Only Arm GNU Toolchain version 14.2.rel1 is supported!!
```
**Fix:** Ensure `ARM_TOOLCHAIN_DIR` ends with `/`:
```bash
-DARM_TOOLCHAIN_DIR=/Applications/ArmGNUToolchain/14.2.rel1/arm-none-eabi/bin/
```

### dynamic_cast fails with -fno-rtti (firmware build)
The ARM firmware build uses `-fno-rtti`, so `dynamic_cast` won't work. Use direct casts instead:
```cpp
// Wrong (fails on firmware):
if (field && dynamic_cast<NumberEdit*>(field)) { ... }

// Right:
if (field && ((NumberEdit*)field)->getFp16Mode()) { ... }
```

### Python dependencies missing during configure
Font/translation generation scripts require Pillow, jinja2, etc. from a Python venv:
```bash
uv venv --python 3.14 && source .venv/bin/activate
uv pip install Pillow clang lz4 jinja2
```

### Stale version in simulator after rebuild
If the simulator still shows an old version string, you need to:
1. Reconfigure with `EDGETX_VERSION_TAG` set
2. Rebuild both firmware and simulator plugins
3. Copy .dylib files to simulator.app/Contents/MacOS/

## Build Performance Tips

1. **Always use Ninja** — significantly faster than Makefiles for parallel builds
2. **Set CMAKE_BUILD_PARALLEL_LEVEL** — controls max concurrent jobs
3. **Clean build dir between PCB targets** — `rm -rf build/arm-none-eabi` before reconfiguring
4. **Watch Activity Monitor** — all cores should be active during compilation

## FP16 Telemetry Fields (DigitEdit)

FP16 mode uses extended NumberEdit with cursor-based digit editing for Scale and Offset fields:
- Scale range: 0.01 to 1000.00 (positive only, no +/- toggle)
- Offset range: -1000.00 to +1000.00 (sign toggle enabled)
- 2 decimal places, cursor highlights digit position with colored background
- Keyboard buttons change from `<< >>` to `<- ->` in FP16 mode (cursor movement vs fast step)
- Constants defined in `radio/src/fp16.h`: FP16_SCALE_MIN/MAX, FP16_OFFSET_MIN/MAX
