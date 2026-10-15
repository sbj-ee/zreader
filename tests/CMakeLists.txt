# One Qt Test executable per area (tst_*.cpp), all registered with ctest and run
# under the offscreen platform so they work headless.
add_library(zreader_testutil STATIC
  EpubFixture.cpp EpubFixture.hpp
)
target_include_directories(zreader_testutil PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zreader_testutil PUBLIC zreader_core Qt6::Test)

function(zreader_add_test name)
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE zreader_testutil Qt6::Test)
  zreader_set_warnings(${name})
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endfunction()

zreader_add_test(tst_version)
zreader_add_test(tst_htmltext)
zreader_add_test(tst_epub)
zreader_add_test(tst_schema)
zreader_add_test(tst_cover)
zreader_add_test(tst_cover_gui)
zreader_add_test(tst_library)
zreader_add_test(tst_watch)

# Widget-library tests: only when Qt Widgets was found (see the top-level CMakeLists.txt).
if(ZREADER_HAVE_WIDGETS)
  function(zreader_add_gui_test name)
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE zreader_gui Qt6::Test)
    zreader_set_warnings(${name})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  endfunction()
  zreader_add_gui_test(tst_infinity_geometry)
  zreader_add_gui_test(tst_infinity_spinner)

  # Renders a PNG strip of spinner frames (manual tool, not a test).
  add_executable(spinner_strip spinner_strip.cpp)
  target_link_libraries(spinner_strip PRIVATE zreader_gui)
  zreader_set_warnings(spinner_strip)
endif()

# WebEngine-dependent tools and tests (the reader view, the app window).
if(ZREADER_HAVE_WEBENGINE)
  add_executable(zreader_shots zreader_shots.cpp)
  target_link_libraries(zreader_shots PRIVATE zreader_app zreader_testutil)
  zreader_set_warnings(zreader_shots)
endif()
