# CMake script: build a real macOS DMG for EdgeTX Companion.
# Creates the app bundle via cmake --install, patches WASM modules, and creates a UDIF DMG with hdiutil.

cmake_minimum_required(VERSION 3.21)

# Configuration
set(STAGING_DIR "${CMAKE_BINARY_DIR}/_DMG_Staging")
set(DMG_SIZE "2g")  # Large enough for app + WASM modules (compressed to ~70MB)
set(DMG_NAME "edgetx-companion-3.0.0")

message(STATUS "=== Building EdgeTX Companion DMG ===")
message(STATUS "Staging directory: ${STAGING_DIR}")

# Clean staging directory
if(EXISTS "${STAGING_DIR}")
  file(REMOVE_RECURSE "${STAGING_DIR}")
endif()

# Install the app into staging directory via cmake --install
message(STATUS "Installing application to staging directory...")
execute_process(
  COMMAND ${CMAKE_COMMAND} --install "${CMAKE_BINARY_DIR}" --prefix "${STAGING_DIR}" --component Runtime
  RESULT_VARIABLE _install_rc
)

if(NOT _install_rc EQUAL 0)
  message(FATAL_ERROR "cmake --install failed")
endif()

# Find the app bundle in staging directory
file(GLOB _app_bundles "${STAGING_DIR}/*.app")
if(NOT _app_bundles)
  message(FATAL_ERROR "No .app bundle found in staging directory")
endif()

list(GET _app_bundles 0 APP_DIR)
message(STATUS "App bundle: ${APP_DIR}")

# Copy WASM modules into the app bundle
if(SIMULATOR_WASM_DIR AND EXISTS "${SIMULATOR_WASM_DIR}")
  set(_macos_dir "${APP_DIR}/Contents/MacOS")
  file(MAKE_DIRECTORY "${_macos_dir}")

  file(GLOB wasm_files "${SIMULATOR_WASM_DIR}/*.wasm")
  foreach(wf IN LISTS wasm_files)
    get_filename_component(wname "${wf}" NAME)
    file(COPY "${wf}" DESTINATION "${_macos_dir}")
    message(STATUS "Copied WASM: ${wname}")
  endforeach()
else()
  message(STATUS "No WASM modules to copy (set SIMULATOR_WASM_DIR)")
endif()

# Remove build artifacts that shouldn't be in the installed app bundle
file(REMOVE_RECURSE "${APP_DIR}/Contents/MacOS/CMakeFiles")
file(REMOVE_RECURSE "${APP_DIR}/Contents/MacOS/radio")
file(REMOVE_RECURSE "${APP_DIR}/Contents/MacOS/wasm-build")
file(REMOVE_RECURSE "${APP_DIR}/Contents/MacOS/wasm-prefix")

# Re-sign the app bundle
message(STATUS "Signing app bundle...")
execute_process(
  COMMAND codesign --remove-signature "${APP_DIR}"
  RESULT_VARIABLE _rc1
)
execute_process(
  COMMAND codesign --force --deep -s - "${APP_DIR}"
  RESULT_VARIABLE _rc2
)

if(NOT (_rc1 EQUAL 0 AND _rc2 EQUAL 0))
  message(WARNING "Code signing returned non-zero (may still work)")
endif()

# Fix broken symlinks (e.g., Homebrew paths) by replacing with actual copies
message(STATUS "Fixing broken symlinks...")
file(GLOB _frameworks "${APP_DIR}/Contents/Frameworks/*.dylib")
foreach(_fw IN LISTS _frameworks)
  get_filename_component(_fw_name "${_fw}" NAME)
  if(IS_SYMLINK "${_fw}")
    file(READ_SYMLINK "${_fw}" _target)
    # Check if symlink points outside the app bundle (starts with ../)
    if(_target MATCHES "^\\.\\./")
      # Try to resolve the relative path first
      get_filename_component(_fw_dir "${_fw}" DIRECTORY)
      get_filename_component(_abs_target "${_fw_dir}/${_target}" ABSOLUTE)
      
      # If that doesn't exist, try common Homebrew paths for SDL2
      if(NOT EXISTS "${_abs_target}")
        set(_alt_targets "")
        if("${_fw_name}" MATCHES "^libSDL")
          list(APPEND _alt_targets "/opt/homebrew/opt/sdl2-compat/lib/${_fw_name}")
          list(APPEND _alt_targets "/opt/homebrew/opt/sdl2/lib/${_fw_name}")
          list(APPEND _alt_targets "/opt/homebrew/opt/sdl3/lib/${_fw_name}")
        endif()
        
        set(_abs_target "")
        foreach(_alt IN LISTS _alt_targets)
          if(EXISTS "${_alt}")
            set(_abs_target "${_alt}")
            break()
          endif()
        endforeach()
      endif()
      
      if(EXISTS "${_abs_target}")
        message(STATUS "Replacing symlink: ${_fw_name} -> ${_target}")
        file(REMOVE "${_fw}")
        execute_process(
          COMMAND cp -L "${_abs_target}" "${_fw}"
          RESULT_VARIABLE _cp_rc
        )
        if(NOT _cp_rc EQUAL 0)
          message(WARNING "Failed to copy ${_fw_name}")
        endif()
      else()
        message(WARNING "Symlink target not found: ${_target}")
      endif()
    endif()
  endif()
endforeach()

# Strip x86_64 slices from any universal libraries - ensure arm64-only binary
if(CMAKE_OSX_ARCHITECTURES STREQUAL "arm64")
  message(STATUS "Stripping x86_64 slices from bundled libraries...")
  file(GLOB _frameworks "${APP_DIR}/Contents/Frameworks/*.dylib" "${APP_DIR}/Contents/Resources/*.dylib")
  foreach(_fw IN LISTS _frameworks)
    get_filename_component(_fw_name "${_fw}" NAME)
    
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

# Create the DMG using hdiutil with proper layout
message(STATUS "Creating DMG...")
set(DMG_PATH "${CMAKE_BINARY_DIR}/${DMG_NAME}.dmg")

# Remove old files
file(REMOVE "${DMG_PATH}" "${CMAKE_BINARY_DIR}/_DMG_Sparsebundle.sparseimage" "${CMAKE_BINARY_DIR}/_DMG_Sparsebundle.sparseimage.dmg")

# Create layout directory
set(LAYOUT_DIR "${CMAKE_BINARY_DIR}/_DMG_Layout")
if(EXISTS "${LAYOUT_DIR}")
  file(REMOVE_RECURSE "${LAYOUT_DIR}")
endif()
file(MAKE_DIRECTORY "${LAYOUT_DIR}")

# Copy app bundle to layout
file(COPY "${APP_DIR}" DESTINATION "${LAYOUT_DIR}")

# Get app bundle name for .DS_Store
get_filename_component(APP_DIR_NAME "${APP_DIR}" NAME)

# Create Applications alias (symlink)
file(CREATE_LINK "/Applications" "${LAYOUT_DIR}/Applications" SYMBOLIC)

# Create .DS_Store with icon layout using Python
find_package(Python3 COMPONENTS Interpreter REQUIRED)
set(DS_STORE_SCRIPT "${CMAKE_BINARY_DIR}/_create_ds_store.py")

# Write Python script template
set(_ds_template "${CMAKE_CURRENT_LIST_DIR}/_create_ds_store.py.in")
file(WRITE "${_ds_template}" [[import ds_store

store = ds_store.DSStore.open('@LAYOUT_DIR@/.DS_Store', 'w+')

# Icon positions - app on left, Applications alias on right
store['@APP_DIR_NAME@']['Iloc'] = (130, 80)
store['Applications']['Iloc'] = (410, 80)

# View options
store['.DS_Store']['icvp'] = {
    'arrangeBy': 'none',
    'backgroundColorRed': 1.0,
    'backgroundColorGreen': 1.0,
    'backgroundColorBlue': 1.0,
    'backgroundType': 0,
    'gridOffsetX': 0.0,
    'gridOffsetY': 0.0,
    'gridSpacing': 100.0,
    'iconSize': 80.0,
    'labelOnBottom': True,
    'scrollPositionX': 0.0,
    'scrollPositionY': 0.0,
    'showIconPreview': False,
    'showItemInfo': False,
    'textSize': 12.0,
    'viewOptionsVersion': 1,
}

store.close()
]])

# Configure the template with CMake variables
configure_file("${_ds_template}" "${DS_STORE_SCRIPT}" @ONLY)

# Install ds_store package if not available
execute_process(
  COMMAND ${Python3_EXECUTABLE} -m pip install --user ds_store
  RESULT_VARIABLE _pip_rc
  OUTPUT_QUIET
  ERROR_QUIET
)

# Create .DS_Store
execute_process(
  COMMAND ${Python3_EXECUTABLE} "${DS_STORE_SCRIPT}"
  RESULT_VARIABLE _ds_rc
)

if(NOT _ds_rc EQUAL 0)
  message(WARNING "Failed to create .DS_Store (icons will use default positions)")
endif()

# Create sparsebundle with HFS+
execute_process(
  COMMAND hdiutil create "${CMAKE_BINARY_DIR}/_DMG_Sparsebundle.sparseimage"
    -volname "edgetx-companion-3.0.0"
    -fs HFS+
    -srcfolder "${LAYOUT_DIR}"
    -size ${DMG_SIZE}
  RESULT_VARIABLE _create_rc
)

if(NOT _create_rc EQUAL 0)
  message(FATAL_ERROR "hdiutil create failed")
endif()

# Convert to compressed UDIF (read-only DMG)
execute_process(
  COMMAND hdiutil convert "${CMAKE_BINARY_DIR}/_DMG_Sparsebundle.sparseimage.dmg"
    -format UDZO
    -o "${DMG_PATH}"
  RESULT_VARIABLE _convert_rc
)

if(NOT _convert_rc EQUAL 0)
  message(FATAL_ERROR "hdiutil convert failed")
endif()

# Clean up intermediate files
file(REMOVE "${CMAKE_BINARY_DIR}/_DMG_Sparsebundle.sparseimage.dmg")
file(REMOVE_RECURSE "${LAYOUT_DIR}")

message(STATUS "DMG created: ${DMG_PATH}")
file(SIZE "${DMG_PATH}" _dmg_size)
message(STATUS "DMG size: ${_dmg_size} bytes")
