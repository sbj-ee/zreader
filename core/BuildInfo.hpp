#pragma once

#include <QString>

namespace zreader {

// Which source this build was made from, baked in at build time (cmake/GenerateBuildInfo.cmake).
// The commit label is "abc1234" (short git commit), "abc1234-dirty" (tracked files changed since that commit) or
// "tarball" (built from a source tarball that carries no commit id).

// Cleans a raw commit string: 7 to 40 hex digits (cut to 7, lower case) with an optional "-dirty", or "tarball".
// Anything else (empty, an unexpanded "$Format:%h$", text) gives "tarball".
QString normalizeCommitLabel(const QString& raw);

// True for exactly "<7 hex>", "<7 hex>-dirty" and "tarball".
bool isValidCommitLabel(const QString& label);

// "0.1.0 (abc1234)": the version with the commit label, as shown in the window title, About and --version.
QString formatVersionLabel(const QString& version, const QString& commitLabel);

// The main window title: "zreader 0.1.0 (abc1234)", or "<book> — zreader 0.1.0 (abc1234)" while a book is open.
QString formatWindowTitle(const QString& version, const QString& commitLabel, const QString& bookTitle = QString());

// This build's commit label (from the generated header), and the two helpers above applied to this build.
QString buildCommitLabel();
QString buildVersionLabel();
QString buildWindowTitle(const QString& bookTitle = QString());

}  // namespace zreader
