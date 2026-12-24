#pragma once

#include "ReaderSettings.hpp"

#include <QDialog>

class QCheckBox;
class QKeySequenceEdit;
class QLabel;
class QLineEdit;
class QPushButton;
class QSettings;
class QSpinBox;
class QTabWidget;
class QTableWidget;

namespace zreader {

class AppearanceForm;
class ShortcutRegistry;
class SpeechForm;

// Preferences: General (library location, import behaviour, watch folders), Reading (the appearance controls),
// Shortcuts (every menu action's key), Updates (check at startup, update server, access token) and, in builds that can
// play sound, Read Aloud. Everything applies as you change it; there is no OK/Cancel. The
// settings themselves live in the settings file (~/.config/sbj-ee/ on Linux) as before.
class PreferencesDialog : public QDialog {
  Q_OBJECT
 public:
  enum Tab { General = 0, Reading = 1, Shortcuts = 2, Updates = 3, ReadAloud = 4 };

  struct Init {
    ReaderSettings reader;
    QString dataDir;      // shown read-only
    QString booksDir;
    QString settingsPath;
    int scanMinutes = 5;  // 0 = never scan automatically
    QSettings* settings = nullptr;  // for the shortcut overrides
    ShortcutRegistry* shortcuts = nullptr;
    bool readAloud = false;  // show the Read Aloud page
  };

  explicit PreferencesDialog(const Init& init, QWidget* parent = nullptr);

  void showTab(Tab tab);
  Tab currentTab() const;
  void setReaderSettings(const ReaderSettings& s);

  AppearanceForm* appearance() const { return appearance_; }
  QSpinBox* scanMinutesSpin() const { return scanMinutes_; }
  QCheckBox* copyOnImportCheck() const { return copyOnImport_; }
  QTableWidget* shortcutTable() const { return table_; }
  QLabel* shortcutMessage() const { return message_; }
  QCheckBox* updateCheckBox() const { return updateCheck_; }
  QLineEdit* updateServerEdit() const { return updateServer_; }
  QLineEdit* updateTokenEdit() const { return updateToken_; }
  QLabel* updateStatusLabel() const { return updateStatus_; }
  QLabel* updateKeyLabel() const { return updateKey_; }
  QLabel* libraryPathLabel() const { return libraryPath_; }
  SpeechForm* speech() const { return speech_; }  // null without the page
  // Sets the shortcut of a row as if the user had typed it (what the key editor does); false when it conflicts.
  bool assignShortcut(const QString& actionId, const QKeySequence& sequence);

 signals:
  void readerSettingsChanged(const zreader::ReaderSettings& settings);
  void scanMinutesChanged(int minutes);
  void watchFoldersRequested();
  void showLibraryFolderRequested();
  void shortcutsChanged();
  void checkForUpdatesRequested();
  void piperChanged();
  void speechSpeedChanged(double speed);

 private:
  void fillShortcuts();
  void refreshRow(int row);
  int rowFor(const QString& id) const;

  QTabWidget* tabs_;
  AppearanceForm* appearance_;
  SpeechForm* speech_ = nullptr;
  QSpinBox* scanMinutes_;
  QCheckBox* copyOnImport_;
  QLabel* libraryPath_;
  QTableWidget* table_;
  QLabel* message_;
  QCheckBox* updateCheck_ = nullptr;
  QLineEdit* updateServer_ = nullptr;
  QLineEdit* updateToken_ = nullptr;
  QLabel* updateStatus_ = nullptr;
  QLabel* updateKey_ = nullptr;
  QPushButton* resetAll_;
  QPushButton* resetOne_;
  QSettings* settings_;
  ShortcutRegistry* registry_;
  bool filling_ = false;
};

}  // namespace zreader
