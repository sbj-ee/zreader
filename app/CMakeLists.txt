# The GUI app. Only added when Qt6::WebEngineWidgets was found (see the top-level
# CMakeLists.txt). Everything is in a static library so the tests can link it.
find_package(Qt6 6.4 REQUIRED COMPONENTS Concurrent WebChannel)

add_library(zreader_app STATIC
  EpubSchemeHandler.cpp EpubSchemeHandler.hpp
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
zreader_set_warnings(zreader_app)

add_executable(zreader main.cpp)
target_link_libraries(zreader PRIVATE zreader_app)
zreader_set_warnings(zreader)
