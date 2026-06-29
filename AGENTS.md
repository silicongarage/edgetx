# EdgeTX — Agent Quick Reference

## What this repo is

EdgeTX — open-source firmware for R/C model radios (STM32-based). C++17 embedded code + native simulator + Qt6 companion desktop app. Version 3.0.

## Structure

- `radio/src/` — firmware source (`hal/`, `targets/`, `gui/`, `lua/`)
- `radio/src/options.h` + `radio/src/CMakeLists.txt` — all CMake options (HELI, LUA, GUI, AUDIO, etc.)
- `companion/` — Qt6 companion desktop app (PC config software)
- `cmake/` — CMake modules, toolchains (`native.cmake`, `arm-none-eabi.cmake`), FetchContent scripts
- `tools/` — build scripts, code formatting, translations, Python helpers
- `docs/` — MkDocs (Material theme) developer docs
- `wasm-modules/` — prebuilt WASM Lua VM binaries

## Git submodules (must be initialized before any build)

```
git submodule update --init --recursive
```

Submodules: `lvgl` (EdgeTX fork, branch release/v8.2), `FreeRTOS`, `stb`, `AccessDenied`, `uf2`. All under `radio/src/thirdparty/`.

## Build system — CMake superbuild

Top-level `CMakeLists.txt` uses `ExternalProject_Add` for two build flows:
- **Native** (`native`) — simulator + companion + unit tests. Toolchain: `cmake/toolchain/native.cmake`
- **ARM** (`arm-none-eabi`) — firmware binaries. Toolchain: `cmake/toolchain/arm-none-eabi.cmake`

### CMake presets (preferred)

```
cmake --preset simu            → configure native build in build/simu
cmake --preset companion       → configure companion-only build in build/companion
cmake --preset firmware        → configure ARM build in build/fw
cmake --build --preset simu    → build simulator
cmake --build --preset companion  → build companion app
cmake --build --preset firmware   → build firmware (.bin + .uf2)
cmake --build --preset tests-radio → build + run radio unit tests (requires Qt6)
```

### Manual configure — firmware (ARM) with Ninja + parallel

**Always use Ninja generator and CMAKE_BUILD_PARALLEL_LEVEL for fast builds.**
See `docs/edgetx-build-guide.md` for full reference.

```bash
export CMAKE_BUILD_PARALLEL_LEVEL=12  # physical cores on this machine

# TX16S firmware
rm -rf build && mkdir build && cd build
cmake -G Ninja \
  -DPCB=X10 -DPCBREV=TX16S \
  -DCMAKE_BUILD_TYPE=Release \
  -DEDGETX_VERSION_TAG=v2.12.2 \
  -DARM_TOOLCHAIN_DIR=/Applications/ArmGNUToolchain/14.2.rel1/arm-none-eabi/bin/ \
  -Wno-dev /Users/buster/Documents/GitHub/edgetx
cmake --build . --target arm-none-eabi-configure firmware libsimulator --parallel 12

# TX16SMK3 firmware (NO PCBREV)
rm -rf build/arm-none-eabi build/native
cmake -G Ninja \
  -DPCB=TX16SMK3 \
  -DCMAKE_BUILD_TYPE=Release \
  -DEDGETX_VERSION_TAG=v2.12.2 \
  -DARM_TOOLCHAIN_DIR=/Applications/ArmGNUToolchain/14.2.rel1/arm-none-eabi/bin/ \
  -Wno-dev /Users/buster/Documents/GitHub/edgetx
cmake --build . --target arm-none-eabi-configure firmware libsimulator --parallel 12
```

### Manual configure — native (simulator / tests) with Ninja + parallel

Simulator plugins must be copied to simulator.app after building:

```bash
export CMAKE_BUILD_PARALLEL_LEVEL=12

cmake -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DEDGETX_VERSION_TAG=v2.12.2 \
  ..
cmake --build . --target native-configure libsimulator --parallel 12

# Copy plugins to app bundle
cp build/native/plugins/libedgetx-*.dylib build/native/simulator.app/Contents/MacOS/
open build/native/simulator.app
```

### PCB target flags

Target build options are defined in `tools/build-common.sh` via `-DPCB=<type> -DPCBREV=<variant>` CMake defines. Full mapping in `get_target_build_options()`. Common examples:

| Target | CMake flags |
|---|---|
| RadioMaster TX16S | `-DPCB=X10 -DPCBREV=TX16S` |
| RadioMaster TX16S Mk3 | `-DPCB=TX16SMK3` (no PCBREV) |
| Taranis QX7 (XLITE) | `-DPCB=XLITE` |
| Taranis X9D+ | `-DPCB=X9D+` |
| FlySky NV14 | `-DPCB=PL18 -DPCBREV=NV14` |
| Jumper T15 | `-DPCB=X10 -DPCBREV=T15` |
| Taranis X9E | `-DPCB=X9E` or `-DPCB=X9E -DSTICKS=HORUS` |

## Testing

Unit tests live in `radio/src/tests/`. They use **GoogleTest** (fetched via FetchContent).

```bash
# Build + run all radio tests:
cmake --build . --target tests-radio

# Only build (don't run):
cmake --build . --target gtests-radio
```

Tests require a native build configured with Qt6 (for test runner). Run from the native build directory.

## Code formatting

- C/C++: `.clang-format` (Google style, Linux braces) — but CI/CI-local tooling uses **uncrustify** via `tools/codeformat.sh` + `tools/copyright-header.txt` + `tools/include-guard.py`.
- Formatting script: `tools/codeformat.sh` (runs on all C/C++/h in `radio/src`, skips thirdparty)
- Also: `tools/clang-format.sh`

## Python tooling

Python scripts in `tools/` handle font bitmap generation, translation encoding, JSON validation, CFN sorting, etc. They need a Python venv with deps from `requirements.txt`:

```bash
uv venv && source .venv/bin/activate  # or: python3 -m venv .venv
uv pip install -r requirements.txt   # or: pip install -r requirements.txt
```

Scripts are auto-invoked by CMake during configure (font/translation generation). Without a venv with Pillow/jinja2/etc., firmware builds fail.

## WASM modules

EdgeTX uses WebAssembly modules for cross-platform Lua VM. Build separately:

```bash
cmake --build . --target wasi-module
```

Requires WASI SDK (fetched automatically). CI builds these on macOS. Prebuilt binaries land in `wasm-modules/`.

## CI scripts (mirror what GitHub Actions runs)

- `tools/commit-tests.sh` — runs unit tests for a given FLAVOR (e.g. `FLAVOR=tx16s`)
- `tools/build-gh.sh` — full firmware build for a given FLAVOR, produces `.bin` / `.uf2`
- `tools/build-companion.sh` — builds the Qt6 companion app (macOS deployment target: 11.0)
- `tools/build-wasm-modules.sh` — builds WASM modules per target group

All three source `tools/build-common.sh` for shared helpers (`get_target_build_options`, `cmake_build_parallel`).

## Key constraints / gotchas

- **Always use Ninja generator** (`-G Ninja`) for fast parallel builds — not Makefiles.
- **Set CMAKE_BUILD_PARALLEL_LEVEL** (e.g., `export CMAKE_BUILD_PARALLEL_LEVEL=12`) for maximum parallelism.
- **ARM_TOOLCHAIN_DIR** must end with `/` or toolchain detection fails.
- **submodules must be initialized** before any build — lvgl and FreeRTOS are needed for firmware compilation.
- **Python venv is required** — the build scripts call Python during CMake configure (font/translation encoding). Without a venv with Pillow/jinja2/etc., firmware builds fail.
- **Build firmware BEFORE simulator** — simulator plugins depend on native build which shares stamp.h.
- **Clean build dir between PCB targets** — `rm -rf build/arm-none-eabi build/native` before reconfiguring.
- **Generator mismatch** — if switching from Makefiles to Ninja (or vice versa), delete CMakeCache.txt and CMakeFiles/.
- `CMAKE_BUILD_TYPE` defaults to `Debug` for native and `Release` for firmware (set by scripts).
- Version strings are controlled by env vars: `EDGETX_VERSION_TAG`, `EDGETX_VERSION_PREFIX`, `EDGETX_VERSION_SUFFIX`. Default suffix is `-selfbuild`.
- The repo uses **Conventional Commits** (enforced in CI).
- FetchContent downloads cache to `.cache/fetchcontent` by default (overridable via `-DFETCHCONTENT_BASE_DIR=...`).
- Companion hwdefs path is `radio/src/boards/hw_defs` (not relative to binary dir).
- Target build options are hardcoded in `tools/build-common.sh` — not in CMake files. If adding a new radio target, update both `PCB_TYPES` in `radio/src/CMakeLists.txt` and the case statement in `build-common.sh`.
- **ARM firmware uses `-fno-rtti`** — no `dynamic_cast` allowed in firmware code. Use direct casts instead.
- TX16SMK3 uses `-DPCB=TX16SMK3` with **no PCBREV** (unlike TX16S which needs `-DPCB=X10 -DPCBREV=TX16S`).
