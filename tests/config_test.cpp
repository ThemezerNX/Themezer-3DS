// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#include "app/config.hpp"
#include "memory_fs.hpp"
#include "test.hpp"

#include <string>
#include <string_view>

using namespace tz;

namespace
{

void putConfig(test::MemoryFs& sd, std::string_view json)
{
    sd.put(kConfigPath, Bytes(json.begin(), json.end()));
}

std::string configText(test::MemoryFs& sd)
{
    const Bytes& data = sd.data(kConfigPath);
    return std::string(data.begin(), data.end());
}

// what 1.3.0 and before saved: no settingsVersion
constexpr std::string_view kOldConfig = R"({
  "backgroundMusic": true,
  "badgeSort": "name",
  "browse": "themeplaza",
  "browseSort": "most-downloaded",
  "checkForUpdates": true,
  "checkItemUpdates": false,
  "language": "system",
  "lastTab": 2,
  "previewMusic": false,
  "qrCamera": "outer-right",
  "sounds": false,
  "splashSort": "name",
  "themeSort": "newest"
})";

} // namespace

TEST(config_fresh_install_has_no_background_music)
{
    test::MemoryFs sd;
    const Config config = Config::load(sd);
    CHECK(!config.backgroundMusic);
    CHECK(config.previewMusic);
    CHECK(config.sounds);
    CHECK(!config.upgraded); // nothing to save yet
}

TEST(config_fresh_install_keeps_music_turned_on)
{
    test::MemoryFs sd;
    Config config = Config::load(sd);
    config.backgroundMusic = true; // turned on in the settings
    REQUIRE(config.save(sd).has_value());
    CHECK(configText(sd).find("\"settingsVersion\": 1") != std::string::npos);

    const Config again = Config::load(sd);
    CHECK(again.backgroundMusic);
    CHECK(!again.upgraded);
    CHECK(Config::load(sd).backgroundMusic); // and every start after
}

TEST(config_old_settings_turn_music_off_once)
{
    test::MemoryFs sd;
    putConfig(sd, kOldConfig);
    Config config = Config::load(sd);
    CHECK(!config.backgroundMusic);
    CHECK(config.upgraded);
    // the rest as it was
    CHECK(!config.previewMusic);
    CHECK(!config.sounds);
    CHECK(!config.checkItemUpdates);
    CHECK(config.browseSource == catalog::Source::ThemePlaza);
    CHECK(config.browseOrder == catalog::Order::MostDownloaded);
    CHECK(config.themeSort == library::Sort::Newest);
    CHECK(config.lastTab == 2);

    // saved at the start, then the user turns it back on: it stays on
    REQUIRE(config.save(sd).has_value());
    const Config saved = Config::load(sd);
    CHECK(!saved.backgroundMusic);
    CHECK(!saved.upgraded);
    CHECK(!saved.previewMusic);
    CHECK(!saved.sounds);

    Config turnedOn = saved;
    turnedOn.backgroundMusic = true;
    REQUIRE(turnedOn.save(sd).has_value());
    const Config later = Config::load(sd);
    CHECK(later.backgroundMusic);
    CHECK(!later.upgraded);
}

TEST(config_old_settings_without_music_stay_off)
{
    test::MemoryFs sd;
    putConfig(sd, R"({"backgroundMusic": false, "previewMusic": true, "sounds": true})");
    Config config = Config::load(sd);
    CHECK(!config.backgroundMusic);
    CHECK(config.upgraded); // still saved once, for the settingsVersion
    CHECK(config.previewMusic);
    CHECK(config.sounds);
    REQUIRE(config.save(sd).has_value());
    CHECK(!Config::load(sd).upgraded);
}

TEST(config_oldest_names_turn_music_off_once)
{
    // the names of the app's first versions
    test::MemoryFs sd;
    putConfig(sd, R"({"Background Music": true, "Check For Updates": false})");
    const Config config = Config::load(sd);
    CHECK(!config.backgroundMusic);
    CHECK(!config.checkForUpdates);
    CHECK(config.upgraded);
}

TEST(config_current_settings_keep_music)
{
    test::MemoryFs sd;
    putConfig(sd, R"({"backgroundMusic": true, "sounds": false, "settingsVersion": 1})");
    Config config = Config::load(sd);
    CHECK(config.backgroundMusic);
    CHECK(!config.sounds);
    CHECK(!config.upgraded);

    putConfig(sd, R"({"backgroundMusic": false, "settingsVersion": 1})");
    CHECK(!Config::load(sd).backgroundMusic);

    // a later version's settings aren't turned off either
    putConfig(sd, R"({"backgroundMusic": true, "settingsVersion": 7})");
    CHECK(Config::load(sd).backgroundMusic);
}

TEST(config_broken_file_has_defaults)
{
    for (std::string_view broken : {std::string_view("{\"backgroundMusic\": tru"), std::string_view("[true]"),
                                    std::string_view(""), std::string_view("\"backgroundMusic\"")})
    {
        test::MemoryFs sd;
        putConfig(sd, broken);
        Config config = Config::load(sd);
        CHECK(!config.backgroundMusic);
        CHECK(config.previewMusic);
        CHECK(config.sounds);
        CHECK(!config.upgraded);

        // the next save is a current one: the user's choice stays
        config.backgroundMusic = true;
        REQUIRE(config.save(sd).has_value());
        CHECK(Config::load(sd).backgroundMusic);
    }
}
