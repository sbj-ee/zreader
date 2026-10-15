# The GUI app. Only added when Qt6::WebEngineWidgets was found (see the top-level
# CMakeLists.txt). The reader view and library UI land here later.
add_executable(zreader main.cpp)
target_link_libraries(zreader PRIVATE zreader_core zreader_gui Qt6::Widgets Qt6::WebEngineWidgets)
zreader_set_warnings(zreader)
