cmake_minimum_required(VERSION 3.25 FATAL_ERROR)

set(CMAKE_POLICY_DEFAULT_CMP0141 NEW CACHE STRING "" FORCE)

if(APPLE)
  # macOS minimum deployment target (11.0+ required by modern Apple SDK libc++ and arm64)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)
  # Build universal binary (Apple Silicon + Intel)
  set(CMAKE_OSX_ARCHITECTURES "x86_64;arm64" CACHE STRING "" FORCE)
endif()

project(StandaloneVST VERSION 0.1.0)

if(PROJECT_IS_TOP_LEVEL)
  if(NOT CMAKE_CXX_STANDARD)
    set(CMAKE_CXX_STANDARD 23)
  endif()
  set(CMAKE_CXX_STANDARD_REQUIRED ON)
  set(CMAKE_CXX_EXTENSIONS OFF)  # -std=c++23, not -std=gnu++23

  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT
      "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>"
      CACHE STRING "" FORCE)
endif()

set(LIB_DIR ${CMAKE_CURRENT_SOURCE_DIR}/libs)

include(cmake/cpm.cmake)
include(cmake/CompilerWarnings.cmake)

# ── Dependencies ────────────────────────────────────────────────────────────

if(EXISTS "${LIB_DIR}/juce/CMakeLists.txt")
  CPMAddPackage(
    NAME JUCE
    SOURCE_DIR ${LIB_DIR}/juce
  )
else()
  CPMAddPackage(
    NAME JUCE
    GIT_TAG 9.0.6
    GITHUB_REPOSITORY juce-framework/JUCE
    SOURCE_DIR ${LIB_DIR}/juce
  )
endif()

if(EXISTS "${LIB_DIR}/googletest/CMakeLists.txt")
  CPMAddPackage(
    NAME GOOGLETEST
    SOURCE_DIR ${LIB_DIR}/googletest
    OPTIONS
      "INSTALL_GTEST OFF"
      "gtest_force_shared_crt ON"
  )
else()
  CPMAddPackage(
    NAME GOOGLETEST
    GITHUB_REPOSITORY google/googletest
    VERSION 1.14.0
    SOURCE_DIR ${LIB_DIR}/googletest
    OPTIONS
      "INSTALL_GTEST OFF"
      "gtest_force_shared_crt ON"
  )
endif()

if(TARGET gtest)
  target_compile_options(gtest PRIVATE -Wno-character-conversion)
endif()

# ── Standalone GUI Application target ───────────────────────────────────────

juce_add_gui_app(StandaloneVST
  COMPANY_NAME             "StandaloneVST"
  BUNDLE_ID                "com.domi.standalonevst"
  PRODUCT_NAME             "Standalone VST"
  VERSION                  0.1.0
  MICROPHONE_PERMISSION_ENABLED FALSE
  ICON_BIG "${CMAKE_CURRENT_LIST_DIR}/assets/icon_1024.png"
  ICON_SMALL "${CMAKE_CURRENT_LIST_DIR}/assets/icon_256.png"
)

# ── Engine module ───────────────────────────────────────────────────────────
#
# standalone_vst/ is a JUCE module containing all hosting, configuration,
# cloning, Kontakt NKI loading, and UI code. Main.cpp lives in src/ and is
# compiled only into the application target so test executables can link
# against the engine module cleanly.

juce_add_module(standalone_vst ALIAS_NAMESPACE standalonevst)

target_compile_options(standalone_vst INTERFACE ${PROJECT_WARNINGS_CXX})

target_compile_definitions(
  standalone_vst
  INTERFACE
    # Enable VST3 (all platforms) and AU (macOS) plugin hosting in the engine module.
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_AU=$<BOOL:${APPLE}>
)

# ── Assemble the application ────────────────────────────────────────────────

target_compile_definitions(StandaloneVST PRIVATE
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:StandaloneVST,JUCE_PRODUCT_NAME>"
  JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:StandaloneVST,JUCE_VERSION>"
)

target_sources(StandaloneVST PRIVATE
  src/Main.cpp
)

juce_add_binary_data(StandaloneVST_BinaryData SOURCES
  assets/icon_256.png
  assets/icon_1024.png
)

target_include_directories(StandaloneVST PRIVATE
  src/
  standalone_vst/
  ${CMAKE_SOURCE_DIR}
)

target_link_libraries(StandaloneVST
  PRIVATE
    standalonevst::standalone_vst
    StandaloneVST_BinaryData
    juce::juce_gui_basics
    juce::juce_gui_extra
    juce::juce_audio_devices
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_cryptography
  PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)

if(APPLE)
  target_link_libraries(StandaloneVST PRIVATE
    "-framework CoreAudioKit"
    "-framework AudioUnit"
    "-framework AudioToolbox"
    "-framework CoreAudio"
    "-framework Cocoa"
  )
elseif(WIN32)
  target_link_libraries(StandaloneVST PRIVATE
    ole32
    shell32
  )
endif()

# ── Tests ───────────────────────────────────────────────────────────────────

enable_testing()
add_subdirectory(test)

# ── Third-party warning suppression ─────────────────────────────────────────

if(APPLE)
  set(_juce_warn_files
      ${LIB_DIR}/juce/modules/juce_audio_processors/juce_audio_processors.mm
      ${LIB_DIR}/juce/modules/juce_audio_processors_headless/juce_audio_processors_headless.mm
  )
  set_source_files_properties(${_juce_warn_files}
      TARGET_DIRECTORY StandaloneVST StandaloneVSTTest
      PROPERTIES COMPILE_OPTIONS
          "-Wno-unnecessary-virtual-specifier;-Wno-deprecated-declarations"
  )
endif()
