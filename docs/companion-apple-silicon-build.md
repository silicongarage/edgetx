# EdgeTX Apple Silicon Companion DMG Build

## Goal
Build an Apple Silicon (arm64) EdgeTX Companion DMG with tx16s and tx16smk3 WASM modules from tag v2.12.2

## Branch
- `companion-apple-silicon` (not pushed to remote, based on v2.12.2)

## What Was Done

### 1. Branch Setup
- Created branch `companion-apple-silicon` from tag v2.12.2

### 2. CMake Presets
- Added `companion` preset to `CMakePresets.json` (was missing)

### 3. WASM Modules
- Built WASM modules for tx16s and tx16smk3 only (not all 40+ targets)
- Modules stored in `wasm-modules/` directory

### 4. Companion Build Configuration
- Configured and built companion with arm64 architecture (`CMAKE_OSX_ARCHITECTURES=arm64`)

### 5. Fixed SDL3 Loading Issue
- **Root cause**: sdl2-compat (brew install sdl) is a wrapper that dynamically loads libSDL3.dylib at runtime
- **Fix**: Bundled `libSDL3.dylib` from `/opt/homebrew/opt/sdl3/lib/` into app bundle `Frameworks/` directory
- Fixed library install names from absolute paths to `@executable_path` references

### 6. Fixed hwdefs Missing Issue
- **Root cause**: v2.12.2 tag doesn't include `hw_defs` JSON files (added in commit df981597c6 after v2.12.2)
- **Fix**: Copied all 53 hwdefs JSON files from `upstream/main` to `radio/src/boards/hw_defs/`
- Updated `HWDEFS_DIR` in `companion/src/CMakeLists.txt` from `${CMAKE_CURRENT_BINARY_DIR}/../../radio/src` to `${CMAKE_SOURCE_DIR}/radio/src/boards/hw_defs`
- Rebuilt companion to include tx16s.json and tx16smk3.json in Qt resources

### 7. Fixed Missing App Icon
- Copied `iconmac.icns` to app bundle's `Resources/` directory
- Updated `Info.plist` with `CFBundleIconFile = iconmac.icns`

### 8. Fixed DMG Layout
- Added `/Applications` symlink for standard macOS drag-and-drop installation
- Created proper DMG structure with app bundle and symlink

## Key Files Modified

| File | Change |
|------|--------|
| `CMakePresets.json` | Added companion preset |
| `companion/src/CMakeLists.txt:136` | Fixed HWDEFS_DIR path |
| `radio/src/boards/hw_defs/` | Added 53 JSON files from upstream/main |

## Build Artifacts

| Artifact | Location |
|----------|----------|
| DMG | `/tmp/edgetx-companion-2.12-fixed.dmg` (49MB) |
| App Bundle | `/tmp/EdgeTX Companion Fixed.app/` |

## DMG Structure
```
edgetx-companion-2.12-fixed.dmg/
├── EdgeTX Companion Fixed.app/    (app bundle with icon)
└── Applications -> /Applications  (drag-and-drop target)
```

## Technical Notes

- **sdl2-compat**: brew install sdl provides sdl2-compat, a wrapper that dynamically loads libSDL3.dylib at runtime
- **hwdefs JSON files**: Added to upstream after v2.12.2 (commit df981597c6)
- **Qt resources**: All hwdefs JSON files are compiled into the app as Qt resources via `hwdefs.qrc`
- **Library paths**: Use `@executable_path` relative references instead of absolute `/opt/homebrew` paths
- **WASM targets**: tx16s and tx16smk3 only (not all 40+ targets)

## Current Status
✅ COMPLETED - All issues resolved, DMG built and ready for testing
