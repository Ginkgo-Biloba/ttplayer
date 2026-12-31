cmake_minimum_required(VERSION 3.24)
set(CMAKE_OSX_DEPLOYMENT_TARGET "14.0" CACHE STRING "Minimum macOS version")
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
project(TTPlayer VERSION 0.1.0 LANGUAGES C CXX OBJCXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_OBJCXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
include(cmake/Dependencies.cmake)
add_compile_options(-Wall -Wextra "$<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>")

find_library(APPKIT AppKit REQUIRED)
find_library(UNIFORM_TYPES UniformTypeIdentifiers REQUIRED)
find_library(CORETEXT CoreText REQUIRED)
find_library(COREAUDIO CoreAudio REQUIRED)
find_library(IMAGEIO ImageIO REQUIRED)
add_library(player_ui STATIC src/macos/PlayerDelegate.mm src/macos/StatusControls.mm src/macos/AppearanceSettings.mm
  src/macos/SettingsWindow.mm src/macos/SettingsControls.mm src/macos/PlayerMenus.mm src/macos/PanelDrag.mm
  src/macos/SkinPanel.mm src/macos/SkinController.mm src/macos/Playback.mm src/macos/PlaylistView.mm
  src/visual/VisualController.mm src/visual/MetalVisual.mm src/visual/spectrum_analyzer.cpp
  src/visual/dream/DreamCore.cpp src/lyrics/Lyrics.cpp src/visual/FullscreenLyrics.mm
  src/macos/AudioOutput.mm src/macos/FontResolver.mm src/macos/PlaylistFile.mm)
target_include_directories(player_ui PUBLIC src/macos src/visual src/lyrics)
target_link_libraries(player_ui PUBLIC "-framework MetalKit" "-framework Metal" "-framework QuartzCore" "${APPKIT}" "${UNIFORM_TYPES}" "${CORETEXT}" "${IMAGEIO}" "${COREAUDIO}" player_audio pugixml miniz)
add_executable(TTPlayer MACOSX_BUNDLE src/macos/main.mm)
target_link_libraries(TTPlayer PRIVATE player_ui)
include(cmake/Skins.cmake)
set_target_properties(TTPlayer PROPERTIES
  MACOSX_BUNDLE_BUNDLE_NAME "千千静听"
  MACOSX_BUNDLE_GUI_IDENTIFIER "com.github.Ginkgo-Biloba.ttplayer"
  MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
  MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
)
set_target_properties(TTPlayer PROPERTIES
  BUILD_WITH_INSTALL_RPATH TRUE
  INSTALL_RPATH "@executable_path/../Frameworks")
set_property(TARGET TTPlayer APPEND PROPERTY LINK_DEPENDS "${bassLibraries}")
add_custom_command(TARGET TTPlayer POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_DIR:TTPlayer>/Contents/Frameworks"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${bassLibraries} "$<TARGET_BUNDLE_DIR:TTPlayer>/Contents/Frameworks/"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${notices}" "$<TARGET_BUNDLE_DIR:TTPlayer>/Contents/Resources/Licenses"
  VERBATIM)
add_custom_command(TARGET TTPlayer POST_BUILD
  COMMAND /usr/bin/codesign --force --sign - "$<TARGET_BUNDLE_DIR:TTPlayer>"
  VERBATIM)
install(TARGETS TTPlayer BUNDLE DESTINATION .)
install(CODE [[
  set(marker "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/Portable.ini")
  if(NOT EXISTS "${marker}" AND NOT IS_SYMLINK "${marker}")
    file(WRITE "${marker}" "")
  endif()
]])

include(CTest)
if(BUILD_TESTING)
  file(MAKE_DIRECTORY "${CMAKE_SOURCE_DIR}/workdir")
  add_executable(paths_test tests/paths.cpp)
  target_include_directories(paths_test PRIVATE src/macos)
  add_test(NAME paths COMMAND paths_test "${CMAKE_SOURCE_DIR}/workdir")
  add_executable(window_test tests/window.mm)
  target_link_libraries(window_test PRIVATE player_ui)
  add_test(NAME window COMMAND window_test "${CMAKE_SOURCE_DIR}/workdir")

  add_executable(dependencies_test tests/dependencies.cpp)
  target_link_libraries(dependencies_test PRIVATE player_audio bassmix miniz pugixml)
  set_target_properties(dependencies_test PROPERTIES BUILD_WITH_INSTALL_RPATH TRUE
    INSTALL_RPATH "@executable_path/TTPlayer.app/Contents/Frameworks")
  add_dependencies(dependencies_test TTPlayer)
  add_test(NAME dependencies COMMAND dependencies_test "${CMAKE_SOURCE_DIR}/workdir"
    "$<TARGET_BUNDLE_DIR:TTPlayer>/Contents/Frameworks")

  add_executable(playback_test tests/playback.cpp)
  target_link_libraries(playback_test PRIVATE player_audio)
  add_dependencies(playback_test TTPlayer)
  add_test(NAME playback COMMAND playback_test "${CMAKE_SOURCE_DIR}/workdir"
    "$<TARGET_BUNDLE_DIR:TTPlayer>/Contents/Frameworks")

  add_executable(audio_core_test tests/audio_core.cpp)
  target_link_libraries(audio_core_test PRIVATE player_audio)
  add_dependencies(audio_core_test TTPlayer)
  add_test(NAME audio_core COMMAND audio_core_test "${CMAKE_SOURCE_DIR}/workdir")

  add_executable(equalizer_test tests/equalizer.mm)
  target_link_libraries(equalizer_test PRIVATE player_ui)
  add_dependencies(equalizer_test TTPlayer)
  add_test(NAME equalizer COMMAND equalizer_test "${CMAKE_SOURCE_DIR}/workdir"
    "$<TARGET_BUNDLE_DIR:TTPlayer>/Contents/Resources")

  add_executable(output_test tests/output.mm)
  target_link_libraries(output_test PRIVATE player_ui)
  add_test(NAME output COMMAND output_test "${CMAKE_SOURCE_DIR}/workdir")

  add_executable(continuation_test tests/continuation.mm)
  target_link_libraries(continuation_test PRIVATE player_ui)
  add_test(NAME continuation COMMAND continuation_test "${CMAKE_SOURCE_DIR}/workdir")

  add_executable(playlist_test tests/playlist.cpp)
  target_link_libraries(playlist_test PRIVATE player_audio)
  add_test(NAME playlist COMMAND playlist_test "${CMAKE_SOURCE_DIR}/workdir")

  add_executable(lyrics_test tests/lyrics.mm)
  target_link_libraries(lyrics_test PRIVATE player_ui)
  add_test(NAME lyrics COMMAND lyrics_test "${CMAKE_SOURCE_DIR}/workdir")
  add_executable(visual_test tests/visual.mm)
  target_link_libraries(visual_test PRIVATE player_ui)
  add_dependencies(visual_test TTPlayer)
  add_test(NAME visual COMMAND visual_test "${CMAKE_SOURCE_DIR}/workdir"
    "$<TARGET_BUNDLE_DIR:TTPlayer>/Contents/Resources")

  add_executable(settings_test tests/settings.mm)
  target_link_libraries(settings_test PRIVATE player_ui)
  add_dependencies(settings_test TTPlayer)
  add_test(NAME settings COMMAND settings_test "${CMAKE_SOURCE_DIR}/workdir"
    "$<TARGET_BUNDLE_DIR:TTPlayer>/Contents/Resources" "${TT_SKIN_SOURCE}")

  add_executable(layout_test tests/layout.mm)
  target_link_libraries(layout_test PRIVATE player_ui)
  add_dependencies(layout_test TTPlayer)
  add_test(NAME layout COMMAND layout_test "${CMAKE_SOURCE_DIR}/workdir"
    "$<TARGET_BUNDLE_DIR:TTPlayer>/Contents/Resources")

  add_executable(resize_test tests/resize.mm)
  target_link_libraries(resize_test PRIVATE player_ui)
  add_dependencies(resize_test TTPlayer)
  add_test(NAME resize COMMAND resize_test "${CMAKE_SOURCE_DIR}/workdir"
    "$<TARGET_BUNDLE_DIR:TTPlayer>/Contents/Resources" "${TT_SKIN_SOURCE}")

  add_executable(skins_test tests/skins.mm)
  target_link_libraries(skins_test PRIVATE player_ui)
  add_dependencies(skins_test TTPlayer)
  add_test(NAME skins COMMAND skins_test "${CMAKE_SOURCE_DIR}/workdir"
    "$<TARGET_BUNDLE_DIR:TTPlayer>/Contents/Resources" "${TT_SKIN_SOURCE}")
  add_test(NAME install_preserves_data COMMAND ${CMAKE_COMMAND}
    "-Dbuild=${CMAKE_BINARY_DIR}" "-Dsource=${TT_SKIN_SOURCE}"
    "-Dworkdir=${CMAKE_SOURCE_DIR}/workdir" -P "${CMAKE_SOURCE_DIR}/tests/install.cmake")
endif()
