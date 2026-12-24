# zreader_gui: widgets that need only Qt Widgets (no WebEngine), so they build and
# are tested wherever Widgets exists: the busy-indicator spinner, themes, the
# library page (sidebar, cover grid, list view) and the background import service.
# The window and reader view that need WebEngine live in app/.
add_library(zreader_gui STATIC
  InfinityGeometry.cpp InfinityGeometry.hpp
  InfinitySpinner.cpp InfinitySpinner.hpp
  ReaderTheme.cpp ReaderTheme.hpp
  LibraryService.cpp LibraryService.hpp
  BookListModel.cpp BookListModel.hpp
  CoverDelegate.cpp CoverDelegate.hpp
  StyleTokens.cpp StyleTokens.hpp
  PdfReaderWidget.cpp PdfReaderWidget.hpp
  PdfReaderSpeech.cpp
  SpeechActions.cpp SpeechActions.hpp
  NoteDialog.cpp NoteDialog.hpp
  PageTurn.cpp PageTurn.hpp
  ReturnActivates.cpp ReturnActivates.hpp
  ShelfLayout.cpp ShelfLayout.hpp
  ShelfView.cpp ShelfView.hpp
  LibraryWidget.cpp LibraryWidget.hpp
  MetadataDialog.cpp MetadataDialog.hpp
  WatchFoldersDialog.cpp WatchFoldersDialog.hpp
  UpdateDialog.cpp UpdateDialog.hpp
  UpdateManager.cpp UpdateManager.hpp
  MacUpdate.cpp MacUpdate.hpp
)
target_include_directories(zreader_gui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zreader_gui PUBLIC zreader_core Qt6::Widgets)
zreader_set_warnings(zreader_gui)
