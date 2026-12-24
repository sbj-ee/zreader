# zreader_core: no Widgets / WebEngine. ePub parsing (libzip + QXmlStreamReader),
# the SQLite library, import and the watch-folder scanner. Qt Gui is used only
# for QImage/QPainter (cover scaling and generated cover tiles).
add_library(zreader_core STATIC
  Version.cpp
  BuildInfo.cpp BuildInfo.hpp
  ZipArchive.cpp ZipArchive.hpp
  HtmlText.cpp HtmlText.hpp
  EpubBook.cpp EpubBook.hpp
  Schema.cpp Schema.hpp
  CoverImage.cpp CoverImage.hpp
  PdfBook.cpp PdfBook.hpp
  TocMatch.cpp TocMatch.hpp
  SpeechText.cpp SpeechText.hpp
  PdfSpeech.cpp PdfSpeech.hpp
  SpeechAudio.cpp SpeechAudio.hpp
  PiperServer.cpp PiperServer.hpp
  SpeechEngine.cpp SpeechEngine.hpp
  Library.cpp Library.hpp
  Anchor.cpp Anchor.hpp
  AnnotationExport.cpp AnnotationExport.hpp
  WatchScanner.cpp WatchScanner.hpp
  EpubResources.cpp EpubResources.hpp
  Minisign.cpp Minisign.hpp
  Update.cpp Update.hpp
  UpdateSigningKey.cpp
  UpdateChecker.cpp UpdateChecker.hpp
  Randombytes.cpp
  "${PROJECT_SOURCE_DIR}/third_party/tweetnacl/tweetnacl.c"
)
# TweetNaCl (public domain, third_party/tweetnacl) does the Ed25519 check for the update signature (Minisign.cpp).
target_include_directories(zreader_core PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${PROJECT_SOURCE_DIR}/third_party/tweetnacl
  ${ZREADER_GENERATED_DIR})
target_link_libraries(zreader_core PUBLIC Qt6::Core Qt6::Gui Qt6::Sql Qt6::Network Qt6::Pdf ${ZREADER_LIBZIP_TARGET})
if(APPLE)
  target_link_libraries(zreader_core PUBLIC "-framework CoreFoundation")  # text encodings (HtmlText.cpp)
endif()
zreader_set_warnings(zreader_core)

# The short git commit, baked in by a target that runs on every build and rewrites the header only when the commit
# (or the dirty state) changed, so an incremental build never shows a stale commit and recompiles BuildInfo.cpp only
# when needed. Override: -DZREADER_GIT_COMMIT=<sha> or the environment variable ZREADER_GIT_COMMIT (tarball builds);
# see cmake/GenerateBuildInfo.cmake. Named zreader_*.hpp so it can never clash with core/Version.hpp on macOS.
set(ZREADER_GIT_COMMIT "" CACHE STRING "Commit id to show in the title and About (default: ask git, else 'tarball')")
set(ZREADER_BUILD_INFO_HEADER "${ZREADER_GENERATED_DIR}/zreader_build_info.hpp")
set(ZREADER_BUILD_INFO_ARGS -DZREADER_SOURCE_DIR=${PROJECT_SOURCE_DIR} -DZREADER_OUT=${ZREADER_BUILD_INFO_HEADER})
if(NOT "${ZREADER_GIT_COMMIT}" STREQUAL "")
  list(APPEND ZREADER_BUILD_INFO_ARGS -DZREADER_GIT_COMMIT=${ZREADER_GIT_COMMIT})
endif()
# Once at configure time (so the header exists for IDEs), then on every build.
execute_process(COMMAND ${CMAKE_COMMAND} ${ZREADER_BUILD_INFO_ARGS} -P "${PROJECT_SOURCE_DIR}/cmake/GenerateBuildInfo.cmake")
add_custom_target(zreader_build_info
  COMMAND ${CMAKE_COMMAND} ${ZREADER_BUILD_INFO_ARGS} -P "${PROJECT_SOURCE_DIR}/cmake/GenerateBuildInfo.cmake"
  BYPRODUCTS "${ZREADER_BUILD_INFO_HEADER}"
  COMMENT "Checking the git commit for the title and About"
  VERBATIM)
add_dependencies(zreader_core zreader_build_info)
