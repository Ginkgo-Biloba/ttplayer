cmake_minimum_required(VERSION 3.20)
project(TTPlayerRebuild LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_compile_definitions(
  WINVER=0x0A00
  _WIN32_WINNT=0x0A00
  NTDDI_VERSION=NTDDI_WIN10_RS2
  UNICODE
  _UNICODE
  NOMINMAX
)

set(TT_3RDPARTY_INCLUDE "C:/appdata/3rdparty/x64-include")
set(TT_3RDPARTY_LIB "C:/appdata/3rdparty/x64-lib")
set(TT_3RDPARTY_BIN "C:/appdata/3rdparty/x64-bin")

# Third-party C/C++ sources compiled without strict project warnings
add_library(tt_thirdparty STATIC
  "${TT_3RDPARTY_INCLUDE}/miniz.c"
  "${TT_3RDPARTY_INCLUDE}/pugixml.cpp"
)
target_include_directories(tt_thirdparty PUBLIC "${TT_3RDPARTY_INCLUDE}")
if(MSVC)
  target_compile_options(tt_thirdparty PRIVATE /utf-8 /W0)
endif()

# Helper function for project C++ targets
function(tt_configure_target target_name)
  target_include_directories(${target_name} PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
  )
  if(MSVC)
    target_compile_options(${target_name} PRIVATE /utf-8 /W4 /permissive-)
  endif()
endfunction()

# Core library (no HWND / UI loop / render / audio dependencies)
add_library(future_core STATIC
  src/core/logger.cpp
  src/core/text.cpp
  src/core/geometry.cpp
  src/core/input.cpp
)
tt_configure_target(future_core)
target_link_libraries(future_core PUBLIC tt_thirdparty)

# Skin library (immutable SkinModel, ZIP + XML + security budgets)
add_library(future_skin STATIC
  src/skin/skin_archive.cpp
  src/skin/skin_loader.cpp
  src/skin/default_skin.cpp
)
tt_configure_target(future_skin)
target_link_libraries(future_skin PUBLIC future_core)

# Win32 platform helpers (DPI, WIC, file dialogs)
add_library(future_win STATIC
  src/win/dpi.cpp
  src/win/theme.cpp
  src/win/wic_decoder.cpp
  src/win/file_dialog.cpp
)
tt_configure_target(future_win)
target_link_libraries(future_win PUBLIC future_core user32 gdi32 ole32 windowscodecs shell32)

# Visual effects & fullscreen layout library
add_library(future_visual STATIC
  src/visual/dream_hd.cpp
  src/visual/spectrum_analyzer.cpp
  src/visual/spectrum.cpp
  src/visual/scope.cpp
  src/visual/starfield.cpp
  src/visual/fullscreen_layout.cpp
)
tt_configure_target(future_visual)
target_link_libraries(future_visual PUBLIC future_skin future_win future_core d2d1 d3d11 d3dcompiler)

# Direct3D 11 / Direct2D 1.3 / DirectWrite 3 renderer
add_library(future_render STATIC
  src/render/d2d_context.cpp
  src/render/skin_renderer.cpp
  src/render/svg_renderer.cpp
)
tt_configure_target(future_render)
target_link_libraries(future_render PUBLIC future_visual future_skin future_win d3d11 dxgi d2d1 dwrite shlwapi)

# Audio engine (BASS + BASS_FX + BASSWASAPI + TagLib)
add_library(future_audio STATIC
  src/audio/tag_reader.cpp
  src/audio/bass_engine.cpp
)
tt_configure_target(future_audio)
target_include_directories(future_audio PRIVATE "${TT_3RDPARTY_INCLUDE}")
target_link_libraries(future_audio PUBLIC
  future_core
  "${TT_3RDPARTY_LIB}/bass.lib"
  "${TT_3RDPARTY_LIB}/bass_fx.lib"
  "${TT_3RDPARTY_LIB}/bassmix.lib"
  "${TT_3RDPARTY_LIB}/basswasapi.lib"
  $<$<CONFIG:Debug>:${TT_3RDPARTY_LIB}/tagd.lib>
  $<$<NOT:$<CONFIG:Debug>>:${TT_3RDPARTY_LIB}/tag.lib>
)

# Playlist model, CUE parser, M3U8 and XML persistence
add_library(future_playlist STATIC
  src/playlist/cue_parser.cpp
  src/playlist/playlist_model.cpp
)
tt_configure_target(future_playlist)
target_link_libraries(future_playlist PUBLIC future_audio future_core)

# Lyrics parser and local loader (LRC, encoding auto-detect, sidecar/tag/dir lookup)
add_library(future_lyrics STATIC
  src/lyrics/lrc_parser.cpp
  src/lyrics/lyric_loader.cpp
)
tt_configure_target(future_lyrics)
target_link_libraries(future_lyrics PUBLIC future_audio future_core)

# Development-only D2D SVG -> PNG debug tool
add_executable(SvgDump
  tools/svg_dump.cpp
)
tt_configure_target(SvgDump)
target_link_libraries(SvgDump PRIVATE future_render future_win future_core ole32)

# Development-only BASS audio engine GUI test bench
add_executable(AudioTest WIN32
  tools/audio_test.cpp
  tools/AudioTest.rc
)
tt_configure_target(AudioTest)
target_link_libraries(AudioTest PRIVATE future_playlist future_audio future_win future_core user32 gdi32 comctl32 shell32 ole32)
if(MSVC)
  target_link_options(AudioTest PRIVATE /MANIFEST:NO)
endif()

# SkinViewer executable (M1 entry)
add_executable(SkinViewer WIN32
  src/skin_viewer/main.cpp
  src/skin_viewer/skin_window.cpp
  src/skin_viewer/viewer_app.cpp
  src/skin_viewer/SkinViewer.rc
)
tt_configure_target(SkinViewer)
target_link_libraries(SkinViewer PRIVATE future_render future_skin future_win future_core user32 gdi32 comctl32 shell32 ole32)
if(MSVC)
  target_link_options(SkinViewer PRIVATE /MANIFEST:NO)
endif()

# Main TTPlayer executable (M2+)
add_executable(TTPlayer WIN32
  src/app/main.cpp
  src/app/player_app.cpp
  src/app/player_config.cpp
  src/app/playlist_view.cpp
  src/app/lyric_view.cpp
  src/app/menu_icons.cpp
  src/app/skin_host.cpp
  src/app/fullscreen_window.cpp
  src/app/desktop_lyrics_window.cpp
  src/app/dialogs.cpp
  src/app/lyric_menu.cpp
  src/app/lyric_editor.cpp
  src/app/hotkeys.cpp
  src/win/dark_dialog.cpp
  src/app/options_dialog.cpp
  src/app/TTPlayer.rc
)
tt_configure_target(TTPlayer)
target_link_libraries(TTPlayer PRIVATE future_lyrics future_playlist future_audio future_render future_visual future_skin future_win future_core user32 gdi32 msimg32 comctl32 comdlg32 shell32 ole32)
if(MSVC)
  target_link_options(TTPlayer PRIVATE /MANIFEST:NO)
endif()

# Install rules
install(TARGETS TTPlayer SkinViewer AudioTest SvgDump RUNTIME DESTINATION .)
install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/Skin/" DESTINATION Skin)

# Third-party audio & tag runtime DLLs
install(FILES
  "${TT_3RDPARTY_BIN}/bass.dll"
  "${TT_3RDPARTY_BIN}/bass_fx.dll"
  "${TT_3RDPARTY_BIN}/bassmix.dll"
  "${TT_3RDPARTY_BIN}/basswasapi.dll"
  "${TT_3RDPARTY_BIN}/bassflac.dll"
  "${TT_3RDPARTY_BIN}/bassape.dll"
  "${TT_3RDPARTY_BIN}/bassalac.dll"
  "${TT_3RDPARTY_BIN}/basswv.dll"
  "${TT_3RDPARTY_BIN}/bassopus.dll"
  "${TT_3RDPARTY_BIN}/bass_aac.dll"
  DESTINATION .
)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(TT_DEBUG_SUFFIX "d")
else()
  set(TT_DEBUG_SUFFIX "")
endif()

install(FILES "${TT_3RDPARTY_BIN}/tag${TT_DEBUG_SUFFIX}.dll" DESTINATION .)

# MSVC C++ runtime DLLs for standalone deployment (Debug installs *d.dll + ucrtbased.dll)
if(MSVC)
  set(_tt_crt_dir "")
  if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(_tt_crt_subpath "debug_nonredist/x64/Microsoft.VC*.DebugCRT")
  else()
    set(_tt_crt_subpath "x64/Microsoft.VC*.CRT")
  endif()
  if(DEFINED ENV{VCToolsRedistDir})
    file(TO_CMAKE_PATH "$ENV{VCToolsRedistDir}" _tt_redist_root)
    file(GLOB _tt_crt_candidates LIST_DIRECTORIES true "${_tt_redist_root}/${_tt_crt_subpath}")
    if(_tt_crt_candidates)
      list(GET _tt_crt_candidates 0 _tt_crt_dir)
    endif()
  endif()
  if(NOT _tt_crt_dir)
    # Fallback: derive VC/Redist/MSVC/*/<subpath> from cl.exe path
    get_filename_component(_tt_vc_dir "${CMAKE_CXX_COMPILER}/../../../../../.." ABSOLUTE)
    file(GLOB _tt_crt_candidates LIST_DIRECTORIES true "${_tt_vc_dir}/Redist/MSVC/*/${_tt_crt_subpath}")
    if(_tt_crt_candidates)
      list(SORT _tt_crt_candidates)
      list(GET _tt_crt_candidates -1 _tt_crt_dir)
    endif()
  endif()
  if(_tt_crt_dir)
    foreach(_tt_crt_base IN ITEMS msvcp140 vcruntime140 vcruntime140_1)
      set(_tt_crt_dll "${_tt_crt_dir}/${_tt_crt_base}${TT_DEBUG_SUFFIX}.dll")
      if(EXISTS "${_tt_crt_dll}")
        install(FILES "${_tt_crt_dll}" DESTINATION .)
      endif()
    endforeach()
  else()
    message(WARNING "Could not locate MSVC x64 CRT directory (${_tt_crt_subpath})")
  endif()

  if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(_tt_ucrt_debug "")
    if(DEFINED ENV{WindowsSdkDir} AND DEFINED ENV{WindowsSDKVersion})
      file(TO_CMAKE_PATH "$ENV{WindowsSdkDir}" _tt_sdk_root)
      string(REGEX REPLACE "[/\\\\]+$" "" _tt_sdk_ver "$ENV{WindowsSDKVersion}")
      if(EXISTS "${_tt_sdk_root}/bin/${_tt_sdk_ver}/x64/ucrt/ucrtbased.dll")
        set(_tt_ucrt_debug "${_tt_sdk_root}/bin/${_tt_sdk_ver}/x64/ucrt/ucrtbased.dll")
      endif()
    endif()
    if(NOT _tt_ucrt_debug AND EXISTS "C:/Windows/System32/ucrtbased.dll")
      set(_tt_ucrt_debug "C:/Windows/System32/ucrtbased.dll")
    endif()
    if(_tt_ucrt_debug)
      install(FILES "${_tt_ucrt_debug}" DESTINATION .)
    endif()
  endif()
endif()

# Unit tests
enable_testing()

add_executable(core_geometry_test tests/core_geometry_test.cpp)
tt_configure_target(core_geometry_test)
target_link_libraries(core_geometry_test PRIVATE future_core)
add_test(NAME core_geometry COMMAND core_geometry_test)

add_executable(core_input_test tests/core_input_test.cpp)
tt_configure_target(core_input_test)
target_link_libraries(core_input_test PRIVATE future_core)
add_test(NAME core_input COMMAND core_input_test)

add_executable(skin_loader_test tests/skin_loader_test.cpp)
tt_configure_target(skin_loader_test)
target_link_libraries(skin_loader_test PRIVATE future_skin future_core)
add_test(NAME skin_loader COMMAND skin_loader_test)

add_executable(audio_playlist_test tests/audio_playlist_test.cpp)
tt_configure_target(audio_playlist_test)
target_link_libraries(audio_playlist_test PRIVATE future_playlist future_audio future_core)
add_test(NAME audio_playlist COMMAND audio_playlist_test)

add_executable(lyrics_parser_test tests/lyrics_parser_test.cpp)
tt_configure_target(lyrics_parser_test)
target_link_libraries(lyrics_parser_test PRIVATE future_lyrics future_audio future_core)
add_test(NAME lyrics_parser COMMAND lyrics_parser_test)
