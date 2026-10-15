# zreader_gui: reusable widgets that need only Qt Widgets (no WebEngine), so they
# build and are tested wherever Widgets exists. The window and reader view that
# need WebEngine live in app/.
add_library(zreader_gui STATIC
  InfinityGeometry.cpp InfinityGeometry.hpp
  InfinitySpinner.cpp InfinitySpinner.hpp
)
target_include_directories(zreader_gui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zreader_gui PUBLIC Qt6::Widgets)
zreader_set_warnings(zreader_gui)
