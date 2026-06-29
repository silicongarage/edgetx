# PR: Native Apple Silicon Support for EdgeTX Companion

## Scope

Changes to build the companion app as native arm64 on Apple Silicon. WASM module building is explicitly out of scope — handled in a follow-up PR.

## Problem Statement

The shipped `EdgeTX Companion 2.12.app` has a **pure x86_64 main binary** — it runs on Apple Silicon Macs only via Rosetta 2 translation. All Qt frameworks and plugins already ship as universal binaries (x86_64 + arm64), but they're never used because the entry point is x86_64-only.

## Current State Analysis

| Component | Architecture | Status |
|---|---|---|
| Main binary (`companion`) | x86_64 only (non-fat) | **FAIL** |
| Qt frameworks (13 libs) | Universal (x86_64 + arm64) | OK |
| Qt plugins (13 dylibs) | Universal (x86_64 + arm64) | OK |
| CI runner (`macosx_cpn.yml`) | `macos-15-intel` | **FAIL** |
| hw_defs JSON files | 53 files present in repo | OK (already fixed) |
| HWDEFS_DIR path | `${CMAKE_SOURCE_DIR}/radio/src/boards/hw_defs` | OK (already fixed) |
| App icon (`iconmac.icns`) | Present, referenced in CMake | OK (already fixed) |
| `CMAKE_OSX_ARCHITECTURES` | Not set anywhere | **FAIL** |
| SDL3 (sdl2-compat runtime dep) | Not bundled | **FAIL** |

## Core Principle

`CMAKE_OSX_ARCHITECTURES` should be **configurable at configure time** so users can build either architecture independently. Default to the host machine's native architecture (`arm64` on Apple Silicon, `x86_64` on Intel).

The build must produce an app with **NO x86_64 dependencies** — main binary, libSDL2, libSDL3, and all simulator libraries must be arm64-only when building on Apple Silicon.

## Changes Required (8 files)

### 1. `cmake/toolchain/native.cmake` — Configurable architecture, default to host

```cmake
# Native toolchain
set(CMAKE_CXX_STANDARD 17)

# Architecture: defaults to host, can be overridden with -DCMAKE_OSX_ARCHITECTURES
if(APPLE AND NOT CMAKE_OSX_ARCHITECTURES)
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
    set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "macOS architecture (arm64 or x86_64)")
  else()
    set(CMAKE_OSX_ARCHITECTURES "x86_64" CACHE STRING "macOS architecture (arm64 or x86_64)")
  endif()
endif()

if(APPLE)
  set(CMAKE_C_FLAGS "-Wno-deprecated-declarations")
  set(CMAKE_CXX_FLAGS "-Wno-deprecated-declarations")
  set(CMAKE_C_FLAGS_DEBUG "-Wno-deprecated-declarations")
  set(CMAKE_CXX_FLAGS_DEBUG "-Wno-deprecated-declarations")
endif()

set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-address-of-packed-member -Wno-deprecated-declarations")

if(MINGW OR WIN32)
  set(CMAKE_OBJECT_PATH_MAX 200)
endif()
```

### 2. `cmake/NativeTargets.cmake` — Bundle SDL3 on Apple Silicon

After line 13 (after the SDL2 check block), add:

```cmake
# On Apple Silicon, sdl2-compat dynamically loads libSDL3.dylib at runtime.
if(APPLE AND SDL2_FOUND)
  find_path(SDL3_LIB_PATH libSDL3.dylib PATHS /opt/homebrew/opt/sdl3/lib)
  if(SDL3_LIB_PATH)
    set(SDL3_BUNDLE_LIB "${SDL3_LIB_PATH}/libSDL3.dylib")
    message(STATUS "Found SDL3: ${SDL3_BUNDLE_LIB}")
  else()
    message(STATUS "SDL3 not found - SDL2 audio/joystick may not work with sdl2-compat")
  endif()
endif()
```

### 3. `companion/src/CMakeLists.txt` — Bundle SDL3 into app Frameworks

In the macOS `install(CODE ...)` block (after macdeployqt and before renaming bundle), add:

```cmake
  # Bundle libSDL3.dylib for sdl2-compat (Apple Silicon Homebrew) - AFTER rename
  set(app_dir \"\${CMAKE_INSTALL_PREFIX}/${COMPANION_OSX_APP_BUNDLE_NAME}.app\")
  find_path(SDL3_PATH libSDL3.dylib PATHS /opt/homebrew/opt/sdl3/lib)
  if(SDL3_PATH AND EXISTS \"\${SDL3_PATH}/libSDL3.dylib\")
    execute_process(
      COMMAND \${CMAKE_COMMAND} -E copy_if_different \"\${SDL3_PATH}/libSDL3.dylib\" \"\${app_dir}/Contents/Frameworks/libSDL3.dylib\"
    )
    execute_process(
      COMMAND install_name_tool -id \"@rpath/libSDL3.dylib\" \"\${app_dir}/Contents/Frameworks/libSDL3.dylib\"
    )
    # CRITICAL: Re-sign SDL3 after install_name_tool modifies it (invalidates signature)
    # Without this, macOS will reject loading the unsigned library and app crashes
    execute_process(
      COMMAND codesign --force --sign - \"\${app_dir}/Contents/Frameworks/libSDL3.dylib\"
    )
    message(STATUS \"Bundled libSDL3.dylib\")
  endif()
```

**Important notes:**
- SDL3 is bundled AFTER renaming the app bundle (to avoid codesign .cstemp file issues)
- SDL3 must be re-signed after `install_name_tool` modifies its install name, otherwise macOS rejects it

### 4. `companion/util/package-dmg-post.cmake` — Strip x86_64 + Extend symlink fix for SDL3

**a) Add architecture stripping after the symlink fix block (after line 127):**

```cmake
# Strip x86_64 slices from any universal libraries — ensure arm64-only binary
if(CMAKE_OSX_ARCHITECTURES STREQUAL "arm64")
  message(STATUS "Stripping x86_64 slices from bundled libraries...")
  file(GLOB _frameworks "${APP_DIR}/Contents/Frameworks/*.dylib" "${APP_DIR}/Contents/Resources/*.dylib")
  foreach(_fw IN LISTS _frameworks)
    get_filename_component(_fw_name "${_fw}" NAME)
    # Skip our own bundled libs that we control
    if(_fw_name MATCHES "^libSDL3")
      continue()
    endif()
    
    # Check if this is a universal binary
    execute_process(
      COMMAND lipo -info "${_fw}"
      OUTPUT_VARIABLE _lipo_info
      ERROR_VARIABLE _lipo_err
      RESULT_VARIABLE _lipo_rc
      OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    
    if(_lipo_rc EQUAL 0 AND _lipo_info MATCHES "x86_64")
      message(STATUS "Stripping x86_64 from: ${_fw_name}")
      execute_process(
        COMMAND lipo -remove x86_64 "${_fw}" -output "${_fw}"
        RESULT_VARIABLE _strip_rc
      )
      if(NOT _strip_rc EQUAL 0)
        message(WARNING "Failed to strip x86_64 from ${_fw_name}")
      endif()
    endif()
  endforeach()
endif()
```

**b) Extend symlink fix for SDL3 (line 98, change):**

```cmake
        if("${_fw_name}" MATCHES "^libSDL")
          list(APPEND _alt_targets "/opt/homebrew/opt/sdl2-compat/lib/${_fw_name}")
          list(APPEND _alt_targets "/opt/homebrew/opt/sdl2/lib/${_fw_name}")
          list(APPEND _alt_targets "/opt/homebrew/opt/sdl3/lib/${_fw_name}")
        endif()
```

### 5. `.github/workflows/macosx_cpn.yml` — Apple Silicon runner + explicit arm64 flag

Line 14, change:

```yaml
    runs-on: macos-14-arm64
```

Line 59, add explicit architecture env var:

```yaml
        env:
          CMAKE_BUILD_PARALLEL_LEVEL: 3
          CMAKE_OSX_ARCHITECTURES: "arm64"   # explicit for this CI runner
```

### 6. `tools/build-companion.sh` — Update deployment target, document architecture override

Lines 32-34, change:

```bash
if [ "$(uname)" = "Darwin" ]; then
    # Apple Silicon requires macOS 11+, Intel Macs need 10.15+
    # Use 13.0 as a safe minimum that works on all modern Macs
    COMMON_OPTIONS="${COMMON_OPTIONS} -DCMAKE_OSX_DEPLOYMENT_TARGET='13.0'"
    # Architecture defaults to host via toolchain/native.cmake
    # Override with -DCMAKE_OSX_ARCHITECTURES=x86_64 or arm64 as needed
fi
```

### 7. `companion/targets/mac/MacOSXBundleInfo.plist.in` — Add LSMinimumSystemVersion

Add after line 34:

```xml
    <key>LSMinimumSystemVersion</key>
    <string>${MACOSX_DEPLOYMENT_TARGET}</string>
```

### 8. `docs/companion-apple-silicon-build.md` — Update with PR changes

Update the notes to reflect that:
- All targets can now be built for Apple Silicon natively
- The app bundle contains only arm64 binaries (no x86_64 slices)
- WASM modules are handled separately

## Commit Order

1. `cmake/toolchain/native.cmake` — Configurable architecture, defaults to host
2. `cmake/NativeTargets.cmake` — Detect SDL3 on Apple Silicon
3. `companion/src/CMakeLists.txt` — Bundle libSDL3.dylib into app Frameworks
4. `companion/util/package-dmg-post.cmake` — Strip x86_64 + extend symlink fix for SDL3
5. `.github/workflows/macosx_cpn.yml` — Apple Silicon CI runner + explicit arm64 flag
6. `tools/build-companion.sh` — Update deployment target, document architecture override
7. `companion/targets/mac/MacOSXBundleInfo.plist.in` — Add LSMinimumSystemVersion
8. `docs/companion-apple-silicon-build.md` — Update with PR changes

## How to Test the Build

### Prerequisites
- Apple Silicon Mac (M1/M2/M3/M4)
- Homebrew installed with Qt6 and SDL2: `brew install qt@6 sdl2`
- Xcode command line tools: `xcode-select --install`

### Step 1: Configure the build
```bash
# Clean any previous builds
rm -rf build

# Configure with CMake preset (arm64 defaults on Apple Silicon)
cmake --preset companion

# Or explicitly set architecture:
# cmake --preset companion -DCMAKE_OSX_ARCHITECTURES=arm64
```

### Step 2: Build the companion app
```bash
cmake --build --preset companion --parallel
```

### Step 3: Package the DMG
`cmake --build` only compiles — it does not create the DMG. You must run either:

**Option A: Install then package (creates DMG in _CPack_Packages):**
```bash
cmake --install build/companion --prefix /tmp/edgetx-test --component Runtime
```

**Option B: Run package target directly:**
```bash
cmake --build build/companion --target package --parallel
```

**DMG location:** `build/companion/_CPack_Packages/Darwin/DragNDrop/edgetx-companion-2.12.2.dmg`

**App bundle location (for testing):** `/tmp/edgetx-test/EdgeTX Companion.app`

### Step 4: Verify architectures
Check that all binaries are arm64-only (no x86_64):

```bash
# Using the installed app:
APP="/tmp/edgetx-test/EdgeTX Companion.app"

# Or using the packaged DMG contents:
# APP="build/companion/_CPack_Packages/Darwin/DragNDrop/edgetx-companion-2.12.2/EdgeTX Companion 2.12.app"

# Main binary - should be arm64 only
lipo -info "$APP/Contents/MacOS/companion"
# Expected: Non-fat file: ... is architecture: arm64

# SDL2 - should be arm64 only
lipo -info "$APP/Contents/Frameworks/libSDL2-*.dylib"

# SDL3 (if bundled) - should be arm64 only
lipo -info "$APP/Contents/Frameworks/libSDL3.dylib"

# Simulator libraries - should all be arm64 only
for f in "$APP/Contents/Resources/libedgetx-*-simulator.dylib"; do
  lipo -info "$f"
done

# Qt frameworks - should be universal (x86_64 + arm64) - this is expected
lipo -info "$APP/Contents/Frameworks/QtCore.framework/Versions/A/QtCore"
# Expected: Architectures in the fat file: ... are: x86_64 arm64
```

### Step 5: Verify no Rosetta
```bash
# Launch the app and check in Activity Monitor
open /tmp/edgetx-test/EdgeTX\ Companion.app

# Or from command line:
ps aux | grep companion
```
Activity Monitor should show "Apple" (not "Intel") for the architecture column.

### Step 6: Test app functionality
- Open a model file
- Connect to a radio (if available)
- Test simulator plugin loading
- Verify audio/joystick works (requires SDL2)

### Troubleshooting

**Build fails with "SDL3 not found"**:
```bash
brew install sdl3
# or verify path: ls /opt/homebrew/opt/sdl3/lib/libSDL3.dylib
```

**Build fails with Qt not found**:
```bash
brew install qt@6
# Ensure CMake can find it:
export QT_DIR=$(brew --prefix qt@6)
```

**DMG packaging fails**:
- Check that staging directory exists: `ls /tmp/edgetx-test/*.app`
- Verify hdiutil is available: `which hdiutil`
- Check Python dependencies: `pip install ds_store`

**App won't launch (sandbox violation)**:
```bash
# Re-sign the app bundle
codesign --remove-signature /tmp/edgetx-test/EdgeTX\ Companion.app
codesign --force --deep -s - /tmp/edgetx-test/EdgeTX\ Companion.app
```

## Build Notes

### Qt Optional Component Errors (Can Be Ignored)

During CPack packaging, you may see errors like:
```
ERROR: Cannot resolve rpath "@rpath/QtPdf.framework/Versions/A/QtPdf"
ERROR: Cannot resolve rpath "@rpath/QtVirtualKeyboard.framework/Versions/A/QtVirtualKeyboard"
ERROR: Cannot resolve rpath "@rpath/QtVirtualKeyboardQml.framework/Versions/A/QtVirtualKeyboardQml"
```

**These errors are harmless and can be ignored.** They occur because:
- QtPdf, QtVirtualKeyboard, and QtVirtualKeyboardQml are optional Qt modules
- They're not installed via Homebrew (only qtbase, qtmultimedia, qtserialport, qtsvg are)
- macdeployqt tries to resolve all @rpath references but fails for missing modules
- The DMG is still created successfully and the app works without these optional components

## Verification Checklist (post-merge)

- [ ] `lipo -info companion` shows single architecture matching the host
- [ ] `file companion` reports "Mach-O 64-bit executable arm64" (on Apple Silicon)
- [ ] `file companion` reports "Mach-O 64-bit executable x86_64" (on Intel, or with override)
- [ ] No universal/fat binary — arm64 build has no x86_64 slice in main binary
- [ ] `file libSDL2-2.0.dylib` reports "Mach-O 64-bit dynamically linked shared library arm64"
- [ ] `file libSDL3.dylib` reports "Mach-O 64-bit dynamically linked shared library arm64"
- [ ] All `libedgetx-*-simulator.dylib` report "Mach-O 64-bit dynamically linked shared library arm64"
- [ ] `lipo -info` on any bundled dylib shows only arm64 (no x86_64)
- [ ] All Qt frameworks/plugins remain universal (unchanged — they're provided by Qt)
- [ ] DMG has proper icon, Applications symlink, and LSMinimumSystemVersion
- [ ] CI on `macos-14-arm64` runner produces working .dmg
- [ ] App launches natively (Activity Monitor shows "Apple" arch, not "Intel")

## Out of Scope (deferred to later PR)

- WASM module building for all 40+ targets (tx16s, tx16smk3 only currently)
- Building WASM modules for different architectures
- Any changes to `radio/src/targets/simu/CMakeLists.txt` or WASI SDK handling

## Technical Notes

- Homebrew's `sdl2` formula on Apple Silicon provides arm64-only libraries (verified)
- Homebrew's `sdl3` formula on Apple Silicon provides arm64-only libraries (verified)
- The `lipo -remove` command is used as a defensive measure to strip x86_64 slices from any universal libraries that may end up in the bundle
- Qt frameworks and plugins are intentionally left as universal — they're provided by Qt's prebuilt binaries and both architectures are supported
- The `CMAKE_OSX_ARCHITECTURES` variable is respected by all CMake targets (main binary, simulator libraries) and by `macdeployqt` when copying runtime dependencies
