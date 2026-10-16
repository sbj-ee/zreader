# zreader_core: no Widgets / WebEngine. ePub parsing (libzip + QXmlStreamReader),
# the SQLite library, import and the watch-folder scanner. Qt Gui is used only
# for QImage/QPainter (cover scaling and generated cover tiles).
add_library(zreader_core STATIC
  Version.cpp
  ZipArchive.cpp ZipArchive.hpp
  HtmlText.cpp HtmlText.hpp
  EpubBook.cpp EpubBook.hpp
  Schema.cpp Schema.hpp
  CoverImage.cpp CoverImage.hpp
  Library.cpp Library.hpp
  Anchor.cpp Anchor.hpp
  AnnotationExport.cpp AnnotationExport.hpp
  WatchScanner.cpp WatchScanner.hpp
  EpubResources.cpp EpubResources.hpp
)
target_include_directories(zreader_core PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${ZREADER_GENERATED_DIR})
target_link_libraries(zreader_core PUBLIC Qt6::Core Qt6::Gui Qt6::Sql ${ZREADER_LIBZIP_TARGET})
zreader_set_warnings(zreader_core)
