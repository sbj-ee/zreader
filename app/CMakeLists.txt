# The GUI app. Only added when Qt6::WebEngineWidgets was found (see the top-level
# CMakeLists.txt). Everything is in a static library so the tests can link it.
find_package(Qt6 6.4 REQUIRED COMPONENTS Concurrent WebChannel)

add_library(zreader_app STATIC
  EpubSchemeHandler.cpp EpubSchemeHandler.hpp
  MathJaxAssets.cpp MathJaxAssets.hpp
  ReaderSettings.cpp ReaderSettings.hpp
  ReaderScript.cpp ReaderScript.hpp
  RichTextDelegate.cpp RichTextDelegate.hpp
  ReaderWidget.cpp ReaderWidget.hpp
  AppearanceDialog.cpp AppearanceDialog.hpp
  MainWindow.cpp MainWindow.hpp
)
target_include_directories(zreader_app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zreader_app PUBLIC zreader_core zreader_gui Qt6::Widgets Qt6::WebEngineWidgets
                                         Qt6::WebChannel Qt6::Concurrent)
target_compile_definitions(zreader_app PRIVATE ZREADER_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
zreader_set_warnings(zreader_app)

add_executable(zreader main.cpp)
target_link_libraries(zreader PRIVATE zreader_app)
zreader_set_warnings(zreader)

# Bundled MathJax (Apache-2.0, see third_party/mathjax/README.md): next to the binary in the build tree ...
set(ZREADER_MATHJAX_DIR "${PROJECT_SOURCE_DIR}/third_party/mathjax")
add_custom_command(TARGET zreader POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:zreader>/mathjax"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${ZREADER_MATHJAX_DIR}/mml-svg.js" "${ZREADER_MATHJAX_DIR}/LICENSE" "${ZREADER_MATHJAX_DIR}/README.md"
          "$<TARGET_FILE_DIR:zreader>/mathjax"
  VERBATIM)

# ... and installed with the app (.deb layout: <prefix>/bin/zreader, <prefix>/share/zreader/mathjax).
# For a macOS bundle the same files go to zreader.app/Contents/Resources/mathjax (the app looks there too).
include(GNUInstallDirs)
install(TARGETS zreader RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES "${ZREADER_MATHJAX_DIR}/mml-svg.js" "${ZREADER_MATHJAX_DIR}/LICENSE" "${ZREADER_MATHJAX_DIR}/README.md"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/zreader/mathjax)
install(FILES "${PROJECT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md" DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/zreader)
