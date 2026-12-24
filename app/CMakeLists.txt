# The GUI app. Only added when Qt6::WebEngineWidgets was found (see the top-level
# CMakeLists.txt). Everything is in a static library so the tests can link it.
find_package(Qt6 6.4 REQUIRED COMPONENTS Concurrent WebChannel)

# Help > About reads the license and the third-party notices from compiled-in resources. The license is the
# repository's top-level LICENSE file (MIT).
set(ZREADER_LICENSE_FILE "${PROJECT_SOURCE_DIR}/LICENSE")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/LICENSE")
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/zreader_about.qrc.in" "${CMAKE_CURRENT_BINARY_DIR}/zreader_about.qrc" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md")

add_library(zreader_app STATIC
  EpubSchemeHandler.cpp EpubSchemeHandler.hpp
  MathJaxAssets.cpp MathJaxAssets.hpp
  ReaderSettings.cpp ReaderSettings.hpp
  ReaderScript.cpp ReaderScript.hpp
  RichTextDelegate.cpp RichTextDelegate.hpp
  ReaderWidget.cpp ReaderWidget.hpp
  ReaderSpeech.cpp
  SpeechSettings.cpp SpeechSettings.hpp
  SpeechForm.cpp SpeechForm.hpp
  AnnotationsDialog.cpp AnnotationsDialog.hpp
  AppearanceDialog.cpp AppearanceDialog.hpp
  PreferencesDialog.cpp PreferencesDialog.hpp
  Shortcuts.cpp Shortcuts.hpp
  MainWindow.cpp MainWindow.hpp
  AppIcon.cpp AppIcon.hpp
  AboutDialog.cpp AboutDialog.hpp
  zreader_icons.qrc
  "${CMAKE_CURRENT_BINARY_DIR}/zreader_about.qrc"
)
target_include_directories(zreader_app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zreader_app PUBLIC zreader_core zreader_gui Qt6::Widgets Qt6::WebEngineWidgets
                                         Qt6::WebChannel Qt6::Concurrent)
target_compile_definitions(zreader_app PRIVATE ZREADER_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
set_target_properties(zreader_app PROPERTIES AUTORCC ON)
# The read-aloud buttons appear only in builds with Qt Multimedia, and not yet on macOS, where it is untried.
if(TARGET zreader_audio AND NOT APPLE)
  target_link_libraries(zreader_app PUBLIC zreader_audio)
  target_compile_definitions(zreader_app PRIVATE ZREADER_HAVE_AUDIO)
endif()
zreader_set_warnings(zreader_app)

add_executable(zreader main.cpp)
target_link_libraries(zreader PRIVATE zreader_app)
zreader_set_warnings(zreader)

# Icon. The window/application icon is compiled in (zreader_icons.qrc, see AppIcon.cpp). On Linux the icons and the
# .desktop file are installed below. On macOS the app becomes a bundle: Info.plist comes from Info.plist.in (bundle id,
# version, minimum macOS, high-DPI, .epub document type, icon) and Contents/Resources holds zreader.icns,
# THIRD_PARTY_NOTICES.md and mathjax/ (the app looks in <bin>/../Resources/mathjax). scripts/package-macos.sh turns the bundle into a .dmg.
set(ZREADER_ICON_DIR "${PROJECT_SOURCE_DIR}/assets/icons")
set(ZREADER_MATHJAX_DIR "${PROJECT_SOURCE_DIR}/third_party/mathjax")
if(APPLE)
  set(ZREADER_ICNS "${ZREADER_ICON_DIR}/zreader.icns")
  set(ZREADER_MJ_FILES "${ZREADER_MATHJAX_DIR}/mml-svg.js" "${ZREADER_MATHJAX_DIR}/LICENSE" "${ZREADER_MATHJAX_DIR}/README.md")
  set(ZREADER_NOTICES "${PROJECT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md")
  target_sources(zreader PRIVATE "${ZREADER_ICNS}" "${ZREADER_NOTICES}" ${ZREADER_MJ_FILES})
  set_source_files_properties("${ZREADER_ICNS}" "${ZREADER_NOTICES}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  set_source_files_properties(${ZREADER_MJ_FILES} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/mathjax)
  set(ZREADER_BUNDLE_ID "com.sbj-ee.zreader")
  set(ZREADER_VERSION "${PROJECT_VERSION}")
  configure_file("${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in" "${CMAKE_CURRENT_BINARY_DIR}/Info.plist" @ONLY)
  set_target_properties(zreader PROPERTIES
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/Info.plist")
endif()

# Bundled MathJax (Apache-2.0, see third_party/mathjax/README.md): next to the binary in the Linux build tree ...
if(NOT APPLE)
  add_custom_command(TARGET zreader POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:zreader>/mathjax"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${ZREADER_MATHJAX_DIR}/mml-svg.js" "${ZREADER_MATHJAX_DIR}/LICENSE" "${ZREADER_MATHJAX_DIR}/README.md"
            "$<TARGET_FILE_DIR:zreader>/mathjax"
    VERBATIM)
endif()

# ... and installed with the app (.deb layout: <prefix>/bin/zreader, <prefix>/share/zreader/mathjax).
# For a macOS bundle the same files go to zreader.app/Contents/Resources/mathjax (the app looks there too).
include(GNUInstallDirs)
install(TARGETS zreader RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} BUNDLE DESTINATION .)
if(NOT APPLE)  # in a macOS bundle these live in Contents/Resources (see above)
  install(FILES "${ZREADER_MATHJAX_DIR}/mml-svg.js" "${ZREADER_MATHJAX_DIR}/LICENSE" "${ZREADER_MATHJAX_DIR}/README.md"
          DESTINATION ${CMAKE_INSTALL_DATADIR}/zreader/mathjax)
  install(FILES "${PROJECT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md" DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/zreader)
endif()

# Linux desktop integration: hicolor icons (PNG sizes + scalable SVG) and the .desktop entry, so the launcher,
# dock and file manager (ePub "Open with") show the icon.
if(NOT APPLE)
  foreach(size 16 32 48 64 128 256 512)
    install(FILES "${ZREADER_ICON_DIR}/zreader-${size}.png"
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps RENAME zreader.png)
  endforeach()
  install(FILES "${ZREADER_ICON_DIR}/zreader.svg"
          DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
  install(FILES "${PROJECT_SOURCE_DIR}/assets/zreader.desktop" DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
endif()
