set(resources "${PROJECT_SOURCE_DIR}/resources")
set(icon "${CMAKE_CURRENT_BINARY_DIR}/TTPlayer.icns")
add_custom_command(OUTPUT "${icon}"
  COMMAND /usr/bin/sips -s format icns "${resources}/Icons/TTPlayer.ico" --out "${icon}"
  DEPENDS "${resources}/Icons/TTPlayer.ico" VERBATIM)
set_target_properties(TTPlayer PROPERTIES MACOSX_BUNDLE_ICON_FILE TTPlayer.icns)
set_source_files_properties("${icon}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
target_sources(TTPlayer PRIVATE "${icon}")
foreach(folder Icons Skin Menus Licenses)
  file(GLOB assets CONFIGURE_DEPENDS "${resources}/${folder}/*")
  list(FILTER assets EXCLUDE REGEX "\\.ico$")
  set_source_files_properties(${assets} PROPERTIES MACOSX_PACKAGE_LOCATION "Resources/${folder}")
  target_sources(TTPlayer PRIVATE ${assets})
  set_property(TARGET TTPlayer APPEND PROPERTY LINK_DEPENDS "${assets}")
endforeach()

set(TT_SKIN_SOURCE "${PROJECT_SOURCE_DIR}/../TTPlayer-5.7.23/Skin" CACHE PATH "外置皮肤目录")
configure_file(cmake/InstallSkins.cmake.in "${CMAKE_CURRENT_BINARY_DIR}/InstallSkins.cmake" @ONLY)
install(SCRIPT "${CMAKE_CURRENT_BINARY_DIR}/InstallSkins.cmake")
