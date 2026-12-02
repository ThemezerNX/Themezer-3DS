// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#pragma once

#include "app/config.hpp"
#include "domain/item_updates.hpp"
#include "domain/report.hpp"
#include "domain/themes.hpp"
#include "services/updater.hpp"
#include "sys/fs.hpp"
#include "ui/scene.hpp"

#include <memory>
#include <optional>

namespace tz
{

// The HOME Menu's storage for this console's region: its theme extdata and its own (for SaveData.dat).
struct HomeStorage
{
    bool ready = false; // false while it's being opened
    std::unique_ptr<Archive> theme;
    std::unique_ptr<Archive> home;
    // Why themes can't be installed, when they can't.
    std::optional<Error> error;
    // What the HOME Menu had selected when the app started, before anything changed.
    themes::Current atStart;
};

class App
{
public:
    static App& get();

    int run(int argc, char** argv);

    Archive& sd() { return *sd_; }
    Config& config() { return config_; }
    void saveConfig();
    ui::SceneStack& scenes() { return scenes_; }
    // The app's language (core/language): the one chosen in the settings when it started, or the console's.
    int language() const { return language_; }
    int systemLanguage() const { return systemLanguage_; } // the console's
    int startLanguage() const { return startLanguage_; }   // the setting's when it started, also when it fell back
    const char* appPath() const { return appPath_; }
    // Started from the Homebrew Launcher as a 3dsx, rather than installed.
    bool homebrew() const { return homebrew_; }

    HomeStorage& homeStorage() { return homeStorage_; }
    // The badge extdata, opened (and made, when missing) the first time; nullptr with the error when it can't be.
    Archive* badges(Error* error = nullptr);

    // The HOME Menu's theme has changed. It shows after the HOME Menu reloads, or after a restart when needed.
    void themeChanged(bool needsRestart);
    // The HOME Menu's badges have changed. It shows them once it reloads, as for a theme (see requestExit()).
    void badgesChanged() { badgesChanged_ = true; }

    // Closes the app, first asking how to show a changed theme or badges (HOME asks it too while there is one).
    // relaunch: start it again after, when it can (canRelaunch) and nothing asks for a reboot instead.
    void requestExit(bool relaunch = false);
    // Whether the app can start itself again as it closes: an installed CIA always, a 3dsx when Luma3DS's homebrew
    // loader started it from the SD card (it then loads the path it's given rather than the Homebrew Launcher).
    bool canRelaunch() const;

    // A newer release, once the update check found one.
    const std::optional<update::Release>& availableUpdate() const { return update_; }

    // A folder on the SD card changed; the page showing it looks again.
    enum class Folder : uint8_t
    {
        Themes,
        Splashes,
        Badges,
    };
    void folderChanged(Folder folder) { ++folderGenerations_[static_cast<size_t>(folder)]; }
    uint32_t folderGeneration(Folder folder) const { return folderGenerations_[static_cast<size_t>(folder)]; }

    // Themezer's answers about the SD card's downloads, from the item update check at the start; empty until then.
    struct ItemUpdates
    {
        std::vector<updates::Download> downloads;
        std::vector<updates::Answer> answers;
    };
    const ItemUpdates& itemUpdates() const { return itemUpdates_; }
    // The newer item a file in the kind's folder is a copy of, or nullptr.
    const updates::Answer* newerItemOf(updates::Kind kind, std::string_view fileName) const;
    // Each newer item once, with a file on the SD card.
    std::vector<updates::Answer> newerItems() const;
    // Items updated: no longer newer.
    void itemsUpdated(const std::vector<std::string>& ids);
    // A file of a download saved anew, not as an update: whatever was known of it no longer holds.
    void downloadSaved(std::string_view path);

    struct Status
    {
        int battery = 5; // 0..5
        bool charging = false;
        int wifi = 0; // 0..3 bars
        bool online = false;
        int hour = 0;
        int minute = 0;
    };
    const Status& status() const { return status_; }

private:
    App() = default;
    bool init(int argc, char** argv);
    void shutdown();
    void openHomeStorage();
    void checkForUpdates();
    void checkItemUpdates();
    void updateHome();
    void updateStatus();
    void offerLastSession();

    std::unique_ptr<Archive> sd_;
    std::unique_ptr<Archive> badgeArchive_;
    std::optional<Error> badgeError_;
    HomeStorage homeStorage_;
    Config config_;
    ui::SceneStack scenes_;
    int language_ = 1;
    int systemLanguage_ = 1; // the console's
    int startLanguage_ = -1;
    const char* appPath_ = nullptr;
    bool homebrew_ = false;
    bool quit_ = false;
    bool themeChanged_ = false;
    bool restartNeeded_ = false;
    bool badgesChanged_ = false;
    bool exitAsked_ = false; // the question of how to close is on screen
    enum class AfterExit : uint8_t
    {
        Nothing,
        ReloadHome,
        Restart,
        Relaunch, // the app again (canRelaunch)
    } afterExit_ = AfterExit::Nothing;
    std::optional<update::Release> update_;
    std::optional<report::Report> lastSession_; // how the last session ended badly, to offer to share
    Status status_;
    u64 nextStatus_ = 0;
    uint32_t folderGenerations_[3] = {};
    ItemUpdates itemUpdates_;
    bool anyNewer_ = false; // in itemUpdates_: the pages ask for every row they draw
};

} // namespace tz
