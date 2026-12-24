cmake_minimum_required(VERSION 3.21)

# zreader only supports Apple Silicon on macOS (same as zterminal / zwriter).
# This must be set before project(). Guarded so an explicit
# -DCMAKE_OSX_ARCHITECTURES=... on the command line still wins.
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin" AND NOT CMAKE_OSX_ARCHITECTURES)
  set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Build architectures for macOS" FORCE)
endif()
set(ZREADER_MACOS_MIN "14.0")
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin" AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "${ZREADER_MACOS_MIN}" CACHE STRING "Minimum macOS version" FORCE)
endif()

# Single source of truth for the version: bump ONLY the VERSION here.
# configure_file() turns it into generated/zreader_version.hpp.
project(zreader VERSION 1.3.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

option(ZREADER_BUILD_TESTS "Build the Qt Test suite" ON)
option(ZREADER_BUILD_APP "Build the GUI app when Qt6 WebEngineWidgets is available" ON)

# Core needs no WebEngine/Widgets: Core, Gui (QImage/QPainter for generated
# covers), Sql (SQLite library DB) and libzip (ePub archives).
find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Sql Network Pdf)

# libzip: prefer pkg-config (Debian, Homebrew), fall back to its CMake package.
find_package(PkgConfig QUIET)
set(ZREADER_LIBZIP_TARGET "")
if(PkgConfig_FOUND)
  pkg_check_modules(LIBZIP IMPORTED_TARGET libzip)
  if(LIBZIP_FOUND)
    set(ZREADER_LIBZIP_TARGET PkgConfig::LIBZIP)
  endif()
endif()
if(NOT ZREADER_LIBZIP_TARGET)
  find_package(libzip CONFIG QUIET)
  if(TARGET libzip::zip)
    set(ZREADER_LIBZIP_TARGET libzip::zip)
  endif()
endif()
if(NOT ZREADER_LIBZIP_TARGET)
  message(FATAL_ERROR "zreader: libzip development files not found "
                      "(apt install libzip-dev / brew install libzip)")
endif()

# Qt Widgets (no WebEngine) is enough for the reusable widgets in gui/, which are
# built and tested whenever it is present.
set(ZREADER_HAVE_WIDGETS OFF)
find_package(Qt6 6.4 QUIET COMPONENTS Widgets)
if(TARGET Qt6::Widgets)
  set(ZREADER_HAVE_WIDGETS ON)
endif()

# The GUI app needs QtWebEngine. Optional: without it the core library, the
# widget library and the test suite still configure, build and run.
set(ZREADER_HAVE_WEBENGINE OFF)
if(ZREADER_BUILD_APP AND ZREADER_HAVE_WIDGETS)
  find_package(Qt6 6.4 QUIET COMPONENTS WebEngineWidgets)
  if(TARGET Qt6::WebEngineWidgets)
    set(ZREADER_HAVE_WEBENGINE ON)
  endif()
endif()

include(cmake/CompilerWarnings.cmake)

set(ZREADER_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/core/version.hpp.in"
  "${ZREADER_GENERATED_DIR}/zreader_version.hpp"
  @ONLY)

add_subdirectory(core)

if(ZREADER_HAVE_WIDGETS)
  message(STATUS "zreader: Qt6 Widgets found -- building zreader_gui")
  add_subdirectory(gui)
else()
  message(STATUS "zreader: Qt6 Widgets not found -- skipping zreader_gui and its tests")
endif()

# Read-aloud playback needs Qt Multimedia. Optional: without it the app has no read-aloud buttons.
find_package(Qt6 6.4 QUIET COMPONENTS Multimedia)
if(TARGET Qt6::Multimedia)
  add_subdirectory(audio)
else()
  message(STATUS "zreader: Qt6 Multimedia not found -- read-aloud playback is not built")
endif()

if(ZREADER_HAVE_WEBENGINE)
  message(STATUS "zreader: Qt6 WebEngineWidgets found -- building the zreader app")
  add_subdirectory(app)
else()
  message(STATUS "zreader: Qt6 WebEngineWidgets not found (or ZREADER_BUILD_APP=OFF) -- "
                 "building the core library and tests only")
endif()

if(ZREADER_BUILD_TESTS)
  find_package(Qt6 6.4 REQUIRED COMPONENTS Test)
  enable_testing()
  add_subdirectory(tests)
endif()

# .deb packaging (CPack, Linux only); see cmake/Packaging.cmake and docs/PACKAGING.md.
include(cmake/Packaging.cmake)
