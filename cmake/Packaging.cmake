# Packaging: a Debian/Ubuntu .deb through CPack (Linux only). `cpack -G DEB` from a Release build configured with
# -DZREADER_DEB_PACKAGE=ON -DZREADER_BUILD_TESTS=OFF (see scripts/package-deb.sh and docs/PACKAGING.md). Without
# ZREADER_DEB_PACKAGE nothing here applies, so a plain `cmake --install` gets no Debian-specific files. The macOS .dmg is built by
# scripts/package-macos.sh (macdeployqt + hdiutil), not by CPack.
#
# Install layout (all under /usr):
#   bin/zreader                         stripped binary; Qt, libzip and WebEngine come from system packages
#   share/zreader/mathjax/              bundled MathJax (the app looks in <bin>/../share/zreader/mathjax)
#   share/icons/hicolor/..., share/applications/zreader.desktop   (from app/CMakeLists.txt)
#   share/doc/zreader/                  copyright, changelog.gz, THIRD_PARTY_NOTICES.md, LICENSE.MathJax
option(ZREADER_DEB_PACKAGE "Configure the Debian .deb (CPack) and its /usr/share/doc files" OFF)
if(NOT ZREADER_DEB_PACKAGE OR NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT ZREADER_HAVE_WEBENGINE)
  return()
endif()

include(GNUInstallDirs)
set(ZREADER_PKG_DIR "${PROJECT_SOURCE_DIR}/packaging/debian")

# The top changelog entry must be the version being packaged (PROJECT_VERSION is the single source of truth).
file(STRINGS "${ZREADER_PKG_DIR}/changelog" _changelog_top LIMIT_COUNT 1)
string(REGEX MATCH "^zreader \\(([^)]+)\\)" _ "${_changelog_top}")
if(NOT CMAKE_MATCH_1 STREQUAL PROJECT_VERSION)
  message(FATAL_ERROR "packaging/debian/changelog starts with version '${CMAKE_MATCH_1}', but the project version "
                      "is ${PROJECT_VERSION}: add a changelog entry for ${PROJECT_VERSION}")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ZREADER_PKG_DIR}/changelog")

# Documentation files that Debian policy expects.
install(FILES "${ZREADER_PKG_DIR}/copyright" DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/zreader)
install(FILES "${PROJECT_SOURCE_DIR}/third_party/mathjax/LICENSE"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/zreader RENAME LICENSE.MathJax)
# The version has no Debian revision, so this is a native package: Debian policy wants changelog.gz (not
# changelog.Debian.gz). Rebuilt whenever packaging/debian/changelog changes. package-deb.sh builds this target
# next to zreader; the app itself does not depend on it.
find_program(ZREADER_GZIP gzip REQUIRED)
set(_changelog_gz "${CMAKE_CURRENT_BINARY_DIR}/packaging/changelog.gz")
add_custom_command(OUTPUT "${_changelog_gz}"
  COMMAND ${CMAKE_COMMAND} -E copy "${ZREADER_PKG_DIR}/changelog" "${CMAKE_CURRENT_BINARY_DIR}/packaging/changelog"
  COMMAND ${ZREADER_GZIP} -9nf "${CMAKE_CURRENT_BINARY_DIR}/packaging/changelog"
  DEPENDS "${ZREADER_PKG_DIR}/changelog"
  COMMENT "Compressing the Debian changelog"
  VERBATIM)
add_custom_target(zreader_deb_changelog ALL DEPENDS "${_changelog_gz}")
install(FILES "${_changelog_gz}" DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/zreader)

set(CPACK_GENERATOR "DEB")
set(CPACK_PACKAGE_NAME "zreader")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_VENDOR "Stephen B. Johnson")
set(CPACK_PACKAGE_CONTACT "Stephen B. Johnson <49662809+sbj-ee@users.noreply.github.com>")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "native ePub reader and library")
set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
set(CPACK_STRIP_FILES TRUE)
set(CPACK_SET_DESTDIR OFF)
set(CPACK_INSTALL_DEFAULT_DIRECTORY_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)

set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "https://github.com/sbj-ee/zreader")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "${CPACK_PACKAGE_CONTACT}")
# The synopsis is CPACK_PACKAGE_DESCRIPTION_SUMMARY; this is the long description only.
set(CPACK_DEBIAN_PACKAGE_DESCRIPTION
    "zreader is a desktop ePub reader with a local library (cover grid and list
views, collections, watch folders, search, bookmarks and remembered reading
position). It renders books with QtWebEngine, in continuous or paged mode,
with light, sepia, dark and terminal themes, and typesets MathML offline with a
bundled MathJax. It works from a local SQLite database: no cloud, no telemetry.")
set(CPACK_DEBIAN_PACKAGE_SECTION "text")
set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "")  # auto: dpkg --print-architecture
set(CPACK_DEBIAN_FILE_NAME "DEB-DEFAULT")  # zreader_<version>_<arch>.deb

# dpkg-shlibdeps finds the linked libraries (Qt 6 libs, libzip, libwebp, ...). These are loaded at run time and
# are invisible to it: the QtWebEngine resource files and the SQLite driver for QtSql. (The QtWebEngineProcess helper,
# libqt6webenginecore6-bin, comes in through the libqt6webenginecore6 dependency that shlibdeps adds.)
# 0.4.0: PDF books use QtPdf; shlibdeps adds libqt6pdf6 (zreader links libQt6Pdf.so.6).
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_DEPENDS "libqt6webengine6-data, libqt6sql6-sqlite")
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "qt6-wayland, qt6-image-formats-plugins, fonts-dejavu-core | fonts-liberation")

# Refresh the icon/desktop caches (only if the tools exist; never fails).
set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA "${ZREADER_PKG_DIR}/postinst;${ZREADER_PKG_DIR}/postrm")
set(CPACK_DEBIAN_PACKAGE_CONTROL_STRICT_PERMISSION ON)

include(CPack)
