# Changelog

All notable changes to zreader. Newest first. Versions follow `CMakeLists.txt`.

## Unreleased

### Added
- **Version and commit in the window title**: `zreader 0.1.0 (abc1234)` (`-dirty` with uncommitted changes, `tarball`
  when the build has no git), with the book title in front while reading. The short commit is baked in at build time
  (`cmake/GenerateBuildInfo.cmake`, refreshed on every build), can be passed with `-DZREADER_GIT_COMMIT=` or the
  `ZREADER_GIT_COMMIT` environment variable for tarball builds, and is carried by `git archive` tarballs
  (`.gitattributes` `export-subst`). `zreader --version` prints the same value.
- **Help > About** now shows the version and commit (same text as the title), copyright, the repository (a private Gitea
  on the home LAN), and scrollable **License** and **Third-party notices** tabs, loaded from compiled-in resources.
  There is no `LICENSE` file yet, so the License tab shows a clearly marked placeholder until one is added.
- `THIRD_PARTY_NOTICES.md` rewritten from what is really in the tree: MathJax (bundled), Qt (LGPL v3, dynamic),
  Qt WebEngine/Chromium, libzip (BSD-3-Clause) and SQLite (public domain, via Qt's driver).
- Tests: `tst_buildinfo` (formatting, dirty and tarball cases), `buildinfo_script` (override, git, git archive, no git,
  no stale value), `tst_about` (title pattern, About contents in all four themes); `zreader_about_shots` for pictures.

### Changed
- The generated version header is `zreader_version.hpp` (it clashed with `core/Version.hpp` on case-insensitive macOS
  file systems; same change as the macOS packaging fix).
