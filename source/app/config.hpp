// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

// The settings, in /3ds/themezer-3ds/config.json, and the app's other files on the SD card.

#pragma once

#include "core/io.hpp"
#include "core/language.hpp"
#include "core/qr_camera.hpp"
#include "domain/library.hpp"
#include "services/catalog.hpp"

namespace tz
{

#define TZ_APP_FOLDER "/3ds/" APP_NAME

constexpr const char* kAppFolder = TZ_APP_FOLDER;
constexpr const char* kConfigPath = TZ_APP_FOLDER "/config.json";
constexpr const char* kCacheFolder = TZ_APP_FOLDER "/cache";
constexpr const char* kBadgeBackupFolder = TZ_APP_FOLDER "/badge-backup";
constexpr const char* kBadgeExportFolder = TZ_APP_FOLDER "/Badge exports";
// there once the HOME Menu's badges were saved as sets in /Badges, the first time the badges page opened
constexpr const char* kBadgesSavedMarker = TZ_APP_FOLDER "/badges-saved";
// where 1.3.0's development builds kept each download's version; removed at the start, as nothing reads it
constexpr const char* kOldItemVersionsPath = TZ_APP_FOLDER "/item-versions.txt";
// A download installed without being kept: written here, installed, and removed again (also when the app starts, for
// one an install that didn't finish left). Not in a folder the library reads.
constexpr const char* kInstallOncePath = TZ_APP_FOLDER "/download.zip";
// what went wrong, for a bug report; written with stdio, hence sdmc:
constexpr const char* kLogPath = "sdmc:" TZ_APP_FOLDER "/log.txt";
// The folder of the app's first builds: what's in it moves to kAppFolder once, but the app itself if it's there.
constexpr const char* kOldAppFolder = "/3ds/Themezer";

// Moves the files in kOldAppFolder to kAppFolder, when there's no kAppFolder yet.
void moveOldAppFolder(FileSystem& sd);

// config.json's settingsVersion, written by every save. 1: background music became off by default, and turned off
// once for the settings saved before (without a settingsVersion).
constexpr int kSettingsVersion = 1;

struct Config
{
    bool backgroundMusic = false; // the app's own, romfs:/bgm.bcstm; off until it has a real song of its own
    bool previewMusic = true; // a theme's music plays in its preview
    bool sounds = true;       // the UI's own sounds
    bool checkForUpdates = true;  // a new version of the app
    bool checkItemUpdates = true; // newer versions of the SD card's downloads, on Themezer
    catalog::Source browseSource = catalog::Source::Themezer;
    catalog::Order browseOrder = catalog::Order::Newest;
    library::Sort themeSort = library::Sort::Name;
    library::Sort splashSort = library::Sort::Name;
    library::Sort badgeSort = library::Sort::Name;
    QrCamera qrCamera = QrCamera::OuterRight;
    int language = kSystemLanguage; // the app's, in place of the console's (core/language); used from the next start
    int lastTab = 0;
    // Not saved: load() changed settings from an older version, to save once.
    bool upgraded = false;

    // Missing or broken settings keep their defaults.
    static Config load(FileSystem& sd);
    Expected<void> save(FileSystem& sd) const;
};

} // namespace tz
