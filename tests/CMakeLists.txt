# One Qt Test executable per area (tst_*.cpp), all registered with ctest and run
# under the offscreen platform so they work headless.
add_library(zreader_testutil STATIC
  EpubFixture.cpp EpubFixture.hpp
)
target_include_directories(zreader_testutil PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zreader_testutil PUBLIC zreader_core Qt6::Test Qt6::Network)
target_compile_definitions(zreader_testutil PUBLIC ZREADER_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")

function(zreader_add_test name)
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE zreader_testutil Qt6::Test)
  zreader_set_warnings(${name})
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endfunction()

zreader_add_test(tst_version)
zreader_add_test(tst_buildinfo)
zreader_add_test(tst_htmltext)
zreader_add_test(tst_epub)
zreader_add_test(tst_epub_compliance)
zreader_add_test(tst_schema)
zreader_add_test(tst_cover)
zreader_add_test(tst_cover_gui)
zreader_add_test(tst_library)
# PDF books (0.4.0): PdfBook over QtPdf, PDF import, linked ePub+PDF books, PDF positions and search.
zreader_add_test(tst_pdf)
# Contents highlight (0.4.1): the deepest matching entry, and a clicked section stays selected.
zreader_add_test(tst_tocmatch)
# Read-aloud: sentences and what the voice is given.
zreader_add_test(tst_speechtext)
zreader_add_test(tst_pdfspeech)
# The speech engine and the Piper process, against a stand-in for Piper (no voice model or sound card needed).
add_executable(fake_piper fake_piper.cpp)
target_link_libraries(fake_piper PRIVATE Qt6::Core Qt6::Network)
zreader_set_warnings(fake_piper)
zreader_add_test(tst_speechengine)
add_dependencies(tst_speechengine fake_piper)
target_compile_definitions(tst_speechengine PRIVATE ZREADER_FAKE_PIPER="$<TARGET_FILE:fake_piper>")
# Reads a text file aloud with a real Piper (manual tool, not a test).
if(TARGET zreader_audio)
  add_executable(zreader_say zreader_say.cpp)
  target_link_libraries(zreader_say PRIVATE zreader_audio)
  zreader_set_warnings(zreader_say)
endif()
zreader_add_test(tst_annotations)
zreader_add_test(tst_watch)
zreader_add_test(tst_epub_resources)
# The in-app updater: minisign signature check (real minisign fixtures), then the logic and the network flow.
zreader_add_test(tst_minisign)
zreader_add_test(tst_update)

# The CMake script that bakes in the git commit (override, git, git archive, tarball, no stale value).
add_test(NAME buildinfo_script
  COMMAND ${CMAKE_COMMAND} -DGEN=${PROJECT_SOURCE_DIR}/cmake/GenerateBuildInfo.cmake
          -DWORK=${CMAKE_CURRENT_BINARY_DIR}/buildinfo_script_work
          -P ${CMAKE_CURRENT_SOURCE_DIR}/build_info_script.cmake)
set_tests_properties(buildinfo_script PROPERTIES TIMEOUT 120)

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
  # The app-wide colour themes: Designer v2.1 warm chrome palettes, selection colours, the palette they produce.
  zreader_add_gui_test(tst_reader_theme)
  # Bright covers dimmed on dark and sepia: luminance function, overlay/border values, delegate pixels.
  zreader_add_gui_test(tst_cover_dim)
  # The updater's dialog and flow (check, offer, download, verify, install, restart prompt) against a fake Gitea.
  zreader_add_gui_test(tst_update_gui)
  target_link_libraries(tst_update_gui PRIVATE zreader_testutil)
  # The Shelf view: spine/layout maths, view behaviour against the other views, the 5,000-book benchmark.
  add_executable(tst_shelf tst_shelf.cpp)
  target_link_libraries(tst_shelf PRIVATE zreader_gui zreader_testutil Qt6::Test)
  zreader_set_warnings(tst_shelf)
  add_test(NAME tst_shelf COMMAND tst_shelf)
  set_tests_properties(tst_shelf PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 300)
  # The page turn: tokens, easing, curl geometry, painter output, overlay animation and drag release.
  add_executable(tst_pageturn tst_pageturn.cpp)
  target_link_libraries(tst_pageturn PRIVATE zreader_gui Qt6::Test)
  zreader_set_warnings(tst_pageturn)
  add_test(NAME tst_pageturn COMMAND tst_pageturn)
  set_tests_properties(tst_pageturn PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
  # The PDF reader widget (0.4.0): fit, zoom, contents, search, selection, bookmarks, position, untouched pages.
  add_executable(tst_pdf_reader tst_pdf_reader.cpp)
  target_link_libraries(tst_pdf_reader PRIVATE zreader_gui zreader_testutil Qt6::Test)
  zreader_set_warnings(tst_pdf_reader)
  add_test(NAME tst_pdf_reader COMMAND tst_pdf_reader)
  set_tests_properties(tst_pdf_reader PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  # Read aloud in the PDF reader: a stand-in for Piper and for the sound device.
  add_executable(tst_read_aloud_pdf tst_read_aloud_pdf.cpp)
  target_link_libraries(tst_read_aloud_pdf PRIVATE zreader_gui zreader_testutil Qt6::Test)
  zreader_set_warnings(tst_read_aloud_pdf)
  add_dependencies(tst_read_aloud_pdf fake_piper)
  target_compile_definitions(tst_read_aloud_pdf PRIVATE ZREADER_FAKE_PIPER="$<TARGET_FILE:fake_piper>")
  add_test(NAME tst_read_aloud_pdf COMMAND tst_read_aloud_pdf)
  set_tests_properties(tst_read_aloud_pdf PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 300)
  # Library page, models, background service, watch-folder dialog (needs the test fixtures).
  add_executable(tst_gui_library tst_gui_library.cpp)
  target_link_libraries(tst_gui_library PRIVATE zreader_gui zreader_testutil Qt6::Test)
  zreader_set_warnings(tst_gui_library)
  add_test(NAME tst_gui_library COMMAND tst_gui_library)
  set_tests_properties(tst_gui_library PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

  # Renders curl contact sheets of made-up pages in every theme (manual tool, not a test).
  add_executable(pageturn_strip pageturn_strip.cpp)
  target_link_libraries(pageturn_strip PRIVATE zreader_gui)
  zreader_set_warnings(pageturn_strip)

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
  add_executable(zreader_loadtime load_timing.cpp)
  target_link_libraries(zreader_loadtime PRIVATE zreader_app zreader_testutil)
  zreader_set_warnings(zreader_loadtime)
  add_executable(zreader_icon_shots zreader_icon_shots.cpp)
  target_link_libraries(zreader_icon_shots PRIVATE zreader_app zreader_testutil)
  zreader_set_warnings(zreader_icon_shots)
  add_executable(zreader_menu_shots zreader_menu_shots.cpp)
  target_link_libraries(zreader_menu_shots PRIVATE zreader_app zreader_testutil)
  zreader_set_warnings(zreader_menu_shots)
  add_executable(zreader_metadata_shots zreader_metadata_shots.cpp)
  target_link_libraries(zreader_metadata_shots PRIVATE zreader_app zreader_testutil)
  zreader_set_warnings(zreader_metadata_shots)
  add_executable(zreader_annotation_shots zreader_annotation_shots.cpp)
  target_link_libraries(zreader_annotation_shots PRIVATE zreader_app zreader_testutil)
  zreader_set_warnings(zreader_annotation_shots)
  add_executable(zreader_pdf_shots zreader_pdf_shots.cpp)
  target_link_libraries(zreader_pdf_shots PRIVATE zreader_app zreader_testutil)
  zreader_set_warnings(zreader_pdf_shots)
  add_executable(zreader_spine_shots zreader_spine_shots.cpp)
  target_link_libraries(zreader_spine_shots PRIVATE zreader_app zreader_testutil)
  zreader_set_warnings(zreader_spine_shots)
  add_executable(zreader_shelf_shots zreader_shelf_shots.cpp)
  target_link_libraries(zreader_shelf_shots PRIVATE zreader_app zreader_testutil)
  zreader_set_warnings(zreader_shelf_shots)
  add_executable(zreader_pageturn_shots zreader_pageturn_shots.cpp)
  target_link_libraries(zreader_pageturn_shots PRIVATE zreader_app zreader_testutil)
  zreader_set_warnings(zreader_pageturn_shots)
  add_executable(zreader_polish_shots zreader_polish_shots.cpp)
  target_link_libraries(zreader_polish_shots PRIVATE zreader_app zreader_testutil)
  zreader_set_warnings(zreader_polish_shots)

  # Loads real chapters into QtWebEngine: scheme handler, safety flags, position mapping, panels.
  add_executable(tst_reader tst_reader.cpp)
  target_link_libraries(tst_reader PRIVATE zreader_app zreader_testutil Qt6::Test)
  zreader_set_warnings(tst_reader)
  # QtWebEngine's software scene graph crashes under QT_QPA_PLATFORM=offscreen (Qt 6.4), so the
  # WebEngine tests run on an X server: xvfb-run when it exists, else the current DISPLAY, else
  # the test skips itself.
  find_program(ZREADER_XVFB_RUN xvfb-run)
  if(ZREADER_XVFB_RUN)
    add_test(NAME tst_reader COMMAND ${ZREADER_XVFB_RUN} -a -s "-screen 0 1280x1024x24" $<TARGET_FILE:tst_reader>)
  else()
    add_test(NAME tst_reader COMMAND tst_reader)
  endif()
  # The whole run is ~6 minutes; QtTest's own watchdog (default 5 min) would abort it first.
  set_tests_properties(tst_reader PROPERTIES TIMEOUT 1200 SKIP_RETURN_CODE 77 ENVIRONMENT "QTEST_FUNCTION_TIMEOUT=1100000")

  # Highlights, notes and bookmarks in the reader view (drawing, selection, restyling, math, panels, export).
  add_executable(tst_annotations_reader tst_annotations_reader.cpp)
  target_link_libraries(tst_annotations_reader PRIVATE zreader_app zreader_testutil Qt6::Test)
  zreader_set_warnings(tst_annotations_reader)
  if(ZREADER_XVFB_RUN)
    add_test(NAME tst_annotations_reader COMMAND ${ZREADER_XVFB_RUN} -a -s "-screen 0 1280x1024x24" $<TARGET_FILE:tst_annotations_reader>)
  else()
    add_test(NAME tst_annotations_reader COMMAND tst_annotations_reader)
  endif()
  set_tests_properties(tst_annotations_reader PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)

  # The page turn in the reader: keys, wheel, margin clicks and drags, reduced motion, styles, themes, settings.
  add_executable(tst_pageturn_reader tst_pageturn_reader.cpp)
  target_link_libraries(tst_pageturn_reader PRIVATE zreader_app zreader_testutil Qt6::Test)
  zreader_set_warnings(tst_pageturn_reader)
  if(ZREADER_XVFB_RUN)
    add_test(NAME tst_pageturn_reader COMMAND ${ZREADER_XVFB_RUN} -a -s "-screen 0 1280x1024x24" $<TARGET_FILE:tst_pageturn_reader>)
  else()
    add_test(NAME tst_pageturn_reader COMMAND tst_pageturn_reader)
  endif()
  set_tests_properties(tst_pageturn_reader PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)

  # Read aloud in the reader view: a stand-in for Piper and for the sound device. Kept on the X server, so it never
  # opens windows on a Wayland desktop.
  add_executable(tst_read_aloud tst_read_aloud.cpp)
  target_link_libraries(tst_read_aloud PRIVATE zreader_app zreader_testutil Qt6::Test)
  zreader_set_warnings(tst_read_aloud)
  add_dependencies(tst_read_aloud fake_piper)
  target_compile_definitions(tst_read_aloud PRIVATE ZREADER_FAKE_PIPER="$<TARGET_FILE:fake_piper>")
  if(ZREADER_XVFB_RUN)
    add_test(NAME tst_read_aloud COMMAND ${ZREADER_XVFB_RUN} -a -s "-screen 0 1280x1024x24" $<TARGET_FILE:tst_read_aloud>)
    set_tests_properties(tst_read_aloud PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=xcb")
  else()
    add_test(NAME tst_read_aloud COMMAND tst_read_aloud)
  endif()
  set_tests_properties(tst_read_aloud PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)

  # The application window: drag and drop, watch folders and the live scanner, import phases, settings restore.
  add_executable(tst_app_window tst_app_window.cpp)
  target_link_libraries(tst_app_window PRIVATE zreader_app zreader_testutil Qt6::Test)
  zreader_set_warnings(tst_app_window)
  if(ZREADER_XVFB_RUN)
    add_test(NAME tst_app_window COMMAND ${ZREADER_XVFB_RUN} -a -s "-screen 0 1280x1024x24" $<TARGET_FILE:tst_app_window>)
  else()
    add_test(NAME tst_app_window COMMAND tst_app_window)
  endif()
  set_tests_properties(tst_app_window PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77)

  # The menu bar, Preferences, keyboard shortcuts and the right-click menus.
  add_executable(tst_menus tst_menus.cpp)
  target_link_libraries(tst_menus PRIVATE zreader_app zreader_testutil Qt6::Test)
  zreader_set_warnings(tst_menus)
  if(ZREADER_XVFB_RUN)
    add_test(NAME tst_menus COMMAND ${ZREADER_XVFB_RUN} -a -s "-screen 0 1280x1024x24" $<TARGET_FILE:tst_menus>)
  else()
    add_test(NAME tst_menus COMMAND tst_menus)
  endif()
  set_tests_properties(tst_menus PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77)

  # The updater in the real window: Help > Check for Updates, Preferences > Updates, nothing contacted by a bare window.
  add_executable(tst_update_app tst_update_app.cpp)
  target_link_libraries(tst_update_app PRIVATE zreader_app zreader_testutil Qt6::Test)
  zreader_set_warnings(tst_update_app)
  if(ZREADER_XVFB_RUN)
    add_test(NAME tst_update_app COMMAND ${ZREADER_XVFB_RUN} -a -s "-screen 0 1280x1024x24" $<TARGET_FILE:tst_update_app>)
  else()
    add_test(NAME tst_update_app COMMAND tst_update_app)
  endif()
  set_tests_properties(tst_update_app PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77)

  # The window title (zreader <version> (<commit>)) and Help > About (version + commit, license, notices).
  add_executable(tst_about tst_about.cpp)
  target_link_libraries(tst_about PRIVATE zreader_app zreader_testutil Qt6::Test)
  zreader_set_warnings(tst_about)
  if(ZREADER_XVFB_RUN)
    add_test(NAME tst_about COMMAND ${ZREADER_XVFB_RUN} -a -s "-screen 0 1280x1024x24" $<TARGET_FILE:tst_about>)
  else()
    add_test(NAME tst_about COMMAND tst_about)
  endif()
  set_tests_properties(tst_about PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77)
  # Screenshots of the title and the About box (manual tool, run under xvfb-run): see the file header.
  # Screenshots of the updater (offer, progress, install, restart prompt, unsigned, bad signature, Preferences > Updates).
  add_executable(zreader_update_shots zreader_update_shots.cpp)
  target_link_libraries(zreader_update_shots PRIVATE zreader_app zreader_testutil)
  zreader_set_warnings(zreader_update_shots)
  add_executable(zreader_about_shots zreader_about_shots.cpp)
  target_link_libraries(zreader_about_shots PRIVATE zreader_app zreader_testutil)
  zreader_set_warnings(zreader_about_shots)
endif()

# Packaging scripts for the macOS bundle (pure shell, runs anywhere): the WebEngine helper must be able to find the bundled Qt
# frameworks, otherwise every book opens as a blank page on the Mac. Uses a fake otool and a trimmed bundle layout.
find_program(ZREADER_BASH bash)
if(ZREADER_BASH)
  add_test(NAME macos_bundle_check
    COMMAND ${ZREADER_BASH} ${CMAKE_CURRENT_SOURCE_DIR}/macos_bundle_check.sh ${PROJECT_SOURCE_DIR}/scripts)
endif()

if(ZREADER_BASH)
  add_test(NAME macos_signing_preflight
    COMMAND ${ZREADER_BASH} ${CMAKE_CURRENT_SOURCE_DIR}/macos_signing_preflight.sh ${PROJECT_SOURCE_DIR}/scripts)
endif()
