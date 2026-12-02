// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#include "scenes/menu.hpp"

#include "app/app.hpp"
#include "app/strings.hpp"
#include "core/language.hpp"
#include "core/motion.hpp"
#include "app_version.h"
#include "gfx/draw.hpp"
#include "gfx/renderer.hpp"
#include "gfx/text.hpp"
#include "scenes/download.hpp"
#include "scenes/errors.hpp"
#include "services/qr.hpp"
#include "services/updater.hpp"
#include "sys/audio.hpp"
#include "sys/sfx.hpp"
#include "ui/list_view.hpp"
#include "ui/overlays.hpp"
#include "ui/widgets.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace tz::scenes
{

using namespace gfx;

namespace
{

constexpr float kRow = 36;

// A list of actions over the bottom screen, with the top screen describing the one selected.
class MenuScene final : public ui::Scene
{
public:
    MenuScene(std::string title, std::vector<ui::Action> actions) : title_(std::move(title)), actions_(std::move(actions))
    {
        sfx::play(sfx::Sound::Open);
        list_.setRowHeight(kRow);
        list_.setCount(static_cast<int>(actions_.size()));
        for (size_t i = 0; i < actions_.size(); ++i)
        {
            if (actions_[i].enabled)
            {
                list_.select(static_cast<int>(i), false);
                break;
            }
        }
    }

    bool covers() const override { return false; }

    void update(ui::Input& input, float dt) override
    {
        appear_ = std::min(1.0f, appear_ + dt * 8);
        hintBar_.update(input, hints_);
        list_.setBounds(0, kHeader, metric::kBottomWidth, metric::kHeight - kHeader - metric::kHintBarHeight);
        const auto event = list_.update(input, dt);
        if (input.pressed(KEY_B | KEY_START))
        {
            sfx::play(sfx::Sound::Close);
            close();
            return;
        }
        if (event == ui::ListView::Event::Activated)
        {
            const ui::Action& action = actions_[list_.selected()];
            if (!action.enabled)
            {
                sfx::play(sfx::Sound::Error);
                return;
            }
            close();
            if (action.run)
                action.run();
        }
    }

    void drawTop() override
    {
        const ui::Action& action = actions_[list_.selected()];
        ui::drawCaption(action.label, action.detail, appear_);
    }

    void drawBottom() override
    {
        fill(withAlpha(color::kScrim, appear_));
        rect(0, 0, metric::kBottomWidth, metric::kHeight, withAlpha(color::kSurfaceSolid, 0.96f * appear_));
        drawText(title_, 16, textTop(kHeader / 2, metric::kTextNormal), metric::kTextNormal, color::kText);
        list_.draw([this](int index, float x, float y, float w, float h, bool selected) {
            const ui::Action& action = actions_[index];
            const float middle = y + h / 2;
            const Color tint = !action.enabled ? color::kTextFaint
                                               : (action.danger ? color::kDanger
                                                                : (selected ? color::kPrimaryLight : color::kTextDim));
            icon(action.icon, x + 18, std::round(middle - metric::kIcon / 2), metric::kIcon, tint);
            const float labelRight = ui::drawActionKey(action.key, x + w - 16, middle);
            drawText(action.label, x + 44, textTop(middle, metric::kTextNormal), metric::kTextNormal,
                     action.enabled ? (action.danger ? color::kDanger : color::kText) : color::kTextFaint, Align::Left,
                     labelRight - x - 44);
        }, {}, [](float x, float y, float w, float h, bool down) {
            ui::drawKey(x, y, w, h, color::kSurfaceHigh, down, metric::kRadius);
        });
        hintBar_.draw(hints_);
    }

private:
    static constexpr float kHeader = 32;
    std::string title_;
    std::vector<ui::Action> actions_;
    ui::ListView list_;
    ui::HintBar hintBar_;
    std::vector<ui::Hint> hints_{{KEY_A, tr("Choose")}, {KEY_B, tr("Back")}};
    float appear_ = 0;
};

void startUpdate(const update::Release& copy, update::InstallKind kind, const char* appPath);

void installUpdate()
{
    const auto& release = App::get().availableUpdate();
    if (!release)
        return;
    const update::InstallKind kind = update::installKind(App::get().appPath());
    if (kind == update::InstallKind::None)
    {
        showError({trf("Version {} is available", release->version),
                   trf("This copy can't update itself. Download the new version from {}.", update::kReleasesPage)});
        return;
    }
    const update::Release copy = *release;
    const char* appPath = App::get().appPath();
    auto& dialog = App::get().scenes().emplace<ui::Dialog>(
        Icon::Update, color::kPrimaryLight, trf("Version {} is available", copy.version),
        trf("You have version {}", APP_VERSION),
        std::vector<ui::DialogButton>{{tr("Not now"), nullptr},
                                      {tr("Install"), [copy, kind, appPath] { startUpdate(copy, kind, appPath); }}});
    if (!copy.notes.empty())
        dialog.setTopText(trf("Version {}", copy.version), copy.notes);
}

void startUpdate(const update::Release& copy, update::InstallKind kind, const char* appPath)
{
    App::get().scenes().push(ui::ProgressOverlay::start<Expected<void>>(
        {trf("Updating to version {}", copy.version), Lane::Network, true, kind == update::InstallKind::Cia,
         color::kPrimary},
        [copy, kind, appPath](ui::TaskProgress& task, const CancelToken& token) {
            task.setStatus(tr("Downloading and installing"));
            net::Client client;
            return update::install(client, copy, kind, appPath, &task.download, token);
        },
        [copy](Expected<void> result) {
            if (!result)
            {
                showError(describe(result.error()));
                return;
            }
            App::get().scenes().emplace<ui::Dialog>(
                Icon::CheckCircle, color::kPrimaryLight, trf("Version {} is installed", copy.version),
                tr("It starts the next time you open the app."),
                std::vector<ui::DialogButton>{{tr("Close the app"), [] { App::get().requestExit(); }}});
            sfx::play(sfx::Sound::Done);
        }));
}

} // namespace

void openMenu(std::vector<ui::Action> pageActions)
{
    std::vector<ui::Action> actions = std::move(pageActions);
    if (auto newer = App::get().newerItems(); !newer.empty())
        actions.push_back({Icon::Update, trn("Update {} item from Themezer", "Update {} items from Themezer", newer.size()),
                           tr("Themezer has newer versions of your downloads"), true, false,
                           [newer = std::move(newer)] { updateItems(newer); }});
    if (const auto& release = App::get().availableUpdate())
        actions.push_back({Icon::Update, trf("Update to version {}", release->version),
                           trf("You have version {}", APP_VERSION), true, false, [] { installUpdate(); }});
    actions.push_back({Icon::Settings, tr("Settings"), {}, true, false, [] { openSettings(); }});
    actions.push_back({Icon::Info, tr("About Themezer-3DS"), tr("Version, credits and licenses"), true, false,
                       [] { openAbout(); }});
    actions.push_back({Icon::Power, tr("Close the app"), {}, true, false, [] { App::get().requestExit(); }});
    App::get().scenes().emplace<MenuScene>(tr("Menu"), std::move(actions));
}

void openChoice(std::string title, std::vector<ui::Action> options)
{
    App::get().scenes().emplace<MenuScene>(std::move(title), std::move(options));
}

// ---------------------------------------------------------------------------------------------------------------------
// Settings

namespace
{

class SettingsScene final : public ui::Scene
{
public:
    SettingsScene()
    {
        list_.setRowHeight(48);
        list_.setCount(static_cast<int>(rows_.size()));
    }

    void update(ui::Input& input, float dt) override
    {
        hintBar_.update(input, hints_);
        list_.setBounds(0, kHeader, metric::kBottomWidth, metric::kHeight - kHeader - metric::kHintBarHeight);
        const auto event = list_.update(input, dt);
        if (input.pressed(KEY_B))
        {
            sfx::play(sfx::Sound::Close);
            App::get().saveConfig();
            close();
            askToRestart();
            return;
        }
        if (event == ui::ListView::Event::Activated)
            change(rows_[list_.selected()].setting);
    }

    void drawTop() override
    {
        fill(color::kBackground);
        gradientV(0, 0, metric::kTopWidth, metric::kHeight, mix(color::kBackground, color::kPrimary, 0.18f),
                  color::kBackground);
        brand(Brand::Icon, std::round((metric::kTopWidth - brandWidth(Brand::Icon)) / 2), 56);
        drawText(tr("Settings"), metric::kTopWidth / 2, textTop(146, metric::kTextLarge), metric::kTextLarge,
                 color::kText, Align::Center);
        drawText(trf("Saved in {}", kConfigPath), metric::kTopWidth / 2, textTop(170, metric::kTextSmall),
                 metric::kTextSmall, color::kTextDim, Align::Center);
    }

    void drawBottom() override
    {
        fill(color::kSurfaceSolid);
        drawText(tr("Settings"), 16, textTop(kHeader / 2, metric::kTextNormal), metric::kTextNormal, color::kText);
        const Config& config = App::get().config();
        list_.draw([&](int index, float x, float y, float w, float h, bool) {
            const Row& row = rows_[index];
            const float middle = y + h / 2;
            float right = x + w - 18;
            if (row.setting == Setting::Language)
            {
                icon(Icon::Languages, x + 18, std::round(middle - metric::kIcon / 2), metric::kIcon,
                     color::kPrimaryLight);
                const char* name = languageName(config.language);
                const float top = textTop(middle, metric::kTextNormal);
                right -= (name ? drawLanguageName(name, right, top, metric::kTextNormal, color::kPrimaryLight,
                                                  Align::Right)
                               : drawText(tr("System"), right, top, metric::kTextNormal, color::kPrimaryLight,
                                          Align::Right)) +
                         12;
            }
            else if (row.setting == Setting::BrowseSource || row.setting == Setting::Camera)
            {
                // a choice, on the right: the site, or the camera
                const bool site = row.setting == Setting::BrowseSource;
                icon(site ? Icon::Globe : Icon::Qr, x + 18, std::round(middle - metric::kIcon / 2), metric::kIcon,
                     color::kPrimaryLight);
                right -= drawText(site ? catalog::sourceName(config.browseSource) : cameraName(config), right,
                                  textTop(middle, metric::kTextNormal), metric::kTextNormal, color::kPrimaryLight,
                                  Align::Right) +
                         12;
            }
            else
            {
                const bool on = isOn(config, row.setting);
                icon(on ? Icon::SquareCheck : Icon::Square, x + 18, std::round(middle - metric::kIcon / 2),
                     metric::kIcon, on ? color::kPrimaryLight : color::kTextDim);
            }
            drawText(row.label, x + 44, textTop(middle - 7.5f, metric::kTextNormal), metric::kTextNormal,
                     color::kText, Align::Left, right - x - 44);
            drawText(row.detail, x + 44, textTop(middle + 8, metric::kTextSmall), metric::kTextSmall,
                     color::kTextDim, Align::Left, right - x - 44);
        }, {}, [](float x, float y, float w, float h, bool down) {
            ui::drawKey(x, y, w, h, color::kSurfaceHigh, down, metric::kRadius);
        });
        hintBar_.draw(hints_);
    }

private:
    static constexpr float kHeader = 32;

    enum class Setting : uint8_t
    {
        BackgroundMusic,
        PreviewMusic,
        Sounds,
        BrowseSource,
        CheckForUpdates,
        ItemUpdates,
        Camera,
        Language,
    };

    struct Row
    {
        Setting setting;
        const char* label;
        const char* detail;
    };

    const std::array<Row, 8> rows_{{
        {Setting::BackgroundMusic, tr("Background music"), tr("Themezer's own tune while you browse")},
        {Setting::PreviewMusic, tr("Music in previews"), tr("A theme's music plays with its preview")},
        {Setting::Sounds, tr("Sound effects"), tr("A sound as you move, open and choose")},
        {Setting::BrowseSource, tr("Browse"), tr("Or SELECT on the globe tab")},
        {Setting::CheckForUpdates, tr("Check for updates"), tr("When the app starts, it looks for a new version")},
        {Setting::ItemUpdates, tr("Check for item updates"),
         tr("When the app starts, it looks for newer versions of your downloads")},
        {Setting::Camera, tr("Scanner camera"), tr("The camera that reads QR codes")},
        {Setting::Language, tr("Language"), tr("System follows the console's language")},
    }};

    // The texts and the font are the language's from the next start: scenes keep their texts, and the Chinese and
    // Korean fonts are loaded once. Not for the one chosen when it started, whose font may have failed to load.
    static void askToRestart()
    {
        App& app = App::get();
        const int language = app.config().language;
        const int shown = shownLanguage(language, app.systemLanguage());
        if (language == app.startLanguage() || shown == app.language())
            return;
        const char* name = languageName(shown);
        // in the new language when its font can be had, the app's otherwise
        auto font = std::make_unique<gfx::OtherFont>(shown);
        std::optional<OtherLanguage> texts;
        if (font->usable())
            texts.emplace(shown);
        auto& dialog = app.scenes().emplace<ui::Dialog>(
            Icon::Languages, color::kPrimaryLight, trf("Restart the app to use {}", name ? name : "English"),
            tr("It shows the new language the next time you open it."),
            std::vector<ui::DialogButton>{{tr("Later"), nullptr},
                                          {app.canRelaunch() ? tr("Restart") : tr("Close the app"),
                                           [] { App::get().requestExit(true); }}});
        if (texts)
            dialog.setFont(std::move(font));
    }

    static const char* cameraName(const Config& config)
    {
        switch (usableQrCamera(config.qrCamera, QrScanner::hasOuterLeftCamera()))
        {
        case tz::QrCamera::OuterLeft:
            return tr("Outer left");
        case tz::QrCamera::Inner:
            return tr("Inner");
        case tz::QrCamera::OuterRight:
            break;
        }
        return tr("Outer right");
    }

    static bool isOn(const Config& config, Setting setting)
    {
        switch (setting)
        {
        case Setting::BackgroundMusic:
            return config.backgroundMusic;
        case Setting::PreviewMusic:
            return config.previewMusic;
        case Setting::Sounds:
            return config.sounds;
        case Setting::CheckForUpdates:
            return config.checkForUpdates;
        case Setting::ItemUpdates:
            return config.checkItemUpdates;
        case Setting::BrowseSource:
        case Setting::Camera:
        case Setting::Language:
            break;
        }
        return false;
    }

    void change(Setting setting)
    {
        Config& config = App::get().config();
        switch (setting)
        {
        case Setting::BackgroundMusic:
            config.backgroundMusic = !config.backgroundMusic;
            if (config.backgroundMusic && audio::available())
                audio::startBackgroundMusic("romfs:/bgm.bcstm");
            else
                audio::pauseBackgroundMusic();
            break;
        case Setting::PreviewMusic:
            config.previewMusic = !config.previewMusic;
            break;
        case Setting::Sounds:
            config.sounds = !config.sounds;
            sfx::setEnabled(config.sounds);
            // the list's Confirm came while they were still off
            if (config.sounds)
                sfx::play(sfx::Sound::Confirm);
            break;
        case Setting::BrowseSource:
            config.browseSource = config.browseSource == catalog::Source::Themezer ? catalog::Source::ThemePlaza
                                                                                   : catalog::Source::Themezer;
            break;
        case Setting::CheckForUpdates:
            config.checkForUpdates = !config.checkForUpdates;
            break;
        case Setting::ItemUpdates:
            config.checkItemUpdates = !config.checkItemUpdates;
            break;
        case Setting::Camera:
            config.qrCamera = nextQrCamera(config.qrCamera, QrScanner::hasOuterLeftCamera());
            break;
        case Setting::Language:
            config.language = nextLanguage(config.language);
            break;
        }
    }

    ui::ListView list_;
    ui::HintBar hintBar_;
    std::vector<ui::Hint> hints_{{KEY_A, tr("Change")}, {KEY_B, tr("Back")}};
};

// ---------------------------------------------------------------------------------------------------------------------
// About

class AboutScene final : public ui::Scene
{
public:
    AboutScene()
    {
        // the notices of the libraries, as built into the app
        if (FILE* file = std::fopen("romfs:/licenses.txt", "rb"))
        {
            char buffer[4096];
            size_t read;
            while ((read = std::fread(buffer, 1, sizeof(buffer), file)) > 0)
                licenses_.append(buffer, read);
            std::fclose(file);
        }
        lines_ = wrap(credits() + "\n\n" + licenses_, metric::kBottomWidth - 32, metric::kTextSmall);
    }

    void update(ui::Input& input, float dt) override
    {
        hintBar_.update(input, hints_);
        // as the lists scroll: a drag past an end gives less and less and springs back, a fling bounces off an end, and
        // the D-pad goes steadily, or a page at a time, stopping at the ends
        const float view = metric::kHeight - kHeader - metric::kHintBarHeight;
        const float maxScroll =
            std::max(0.0f, static_cast<float>(lines_.size()) * lineHeight(metric::kTextSmall) - view);
        const float over = scroll_ - std::clamp(scroll_, 0.0f, maxScroll);
        if (input.dragging)
        {
            scroll_ -= input.dy * (over != 0 ? motion::rubberGive(over, view) : 1.0f);
            velocity_ = 0;
        }
        else
        {
            if (input.touchEnded)
                velocity_ = -input.velocityY;
            // a page at a time, also while it's bouncing; up or down held, once it's back between the ends
            const float page = input.repeated(KEY_RIGHT)  ? metric::kHeight - 80
                               : input.repeated(KEY_LEFT) ? -(metric::kHeight - 80)
                                                          : 0;
            const float held = ((input.held & KEY_DOWN) ? 240 * dt : 0) - ((input.held & KEY_UP) ? 240 * dt : 0);
            if (page != 0 || (held != 0 && over == 0))
            {
                scroll_ = std::clamp(std::clamp(scroll_, 0.0f, maxScroll) + page + held, 0.0f, maxScroll);
                velocity_ = 0;
            }
            else
            {
                motion::coast(scroll_, velocity_, 0, maxScroll, kFriction, dt);
            }
        }
        if (input.pressed(KEY_B))
        {
            sfx::play(sfx::Sound::Close);
            close();
        }
    }

    void drawTop() override
    {
        fill(color::kBackground);
        gradientV(0, 0, metric::kTopWidth, metric::kHeight, mix(color::kBackground, color::kSecondary, 0.16f),
                  color::kBackground);
        brand(Brand::Icon, std::round((metric::kTopWidth - brandWidth(Brand::Icon)) / 2), 22);
        drawText("Themezer-3DS", metric::kTopWidth / 2, textTop(104, metric::kTextLarge), metric::kTextLarge,
                 color::kText, Align::Center);
        drawText(trf("Version {}", APP_VERSION), metric::kTopWidth / 2, textTop(124, metric::kTextSmall),
                 metric::kTextSmall, color::kTextDim, Align::Center);
        drawWrapped(tr("Inspired by Anemone3DS. Free software under the GNU General Public License, "
                       "version 3 or later, with ABSOLUTELY NO WARRANTY. You may share and change it under that "
                       "license. Source code: github.com/ThemezerNX/Themezer-3DS"),
                    32, 142, metric::kTopWidth - 64, metric::kTextSmall, color::kTextDim, 6, Align::Center);
    }

    void drawBottom() override
    {
        fill(color::kSurfaceSolid);
        drawText(tr("Credits and licenses"), 16, textTop(kHeader / 2, metric::kTextNormal), metric::kTextNormal,
                 color::kText);
        pushClip(0, kHeader, metric::kBottomWidth, metric::kHeight - kHeader - metric::kHintBarHeight);
        const float step = lineHeight(metric::kTextSmall);
        const int first = static_cast<int>(scroll_ / step);
        for (int i = std::max(0, first); i < static_cast<int>(lines_.size()); ++i)
        {
            const float y = kHeader + i * step - std::round(scroll_);
            if (y > metric::kHeight)
                break;
            drawText(lines_[i], 16, y, metric::kTextSmall, color::kTextDim);
        }
        popClip();
        hintBar_.draw(hints_);
    }

private:
    static std::string credits()
    {
        return std::string(tr("Themezer-3DS is made by Themezer, inspired by Anemone3DS by Alex Taber (astronautlevel2) and "
                  "the Anemone3DS contributors: LiquidFenrir, daedreth, helloman892, ZetaDesigns, KennLDN, Wizzrobes, "
                  "saibotu, TurtleP, FrozenChen, luigoalma, uyuiyu, GreatWizard, joel16, thedax, Wryyyong, and the "
                  "translators cooolgamer, iveurne, Tristanabs and Angelpro09_xd. Thank you.")) +
               "\n\n" +
               tr("The formats come from 3dbrew, yellows8's 3ds_homemenu_extdatatool (themes), GYTB by MrCheeze and "
                  "Advanced Badge Editor by AntiMach (badges), and Luma3DS (splashes). Icons: Lucide.");
    }

    static constexpr float kHeader = 32;
    static constexpr float kFriction = 4; // how fast a fling slows down, as in the lists
    std::string licenses_;
    std::vector<std::string> lines_;
    float scroll_ = 0;
    float velocity_ = 0; // of a fling or a bounce
    ui::HintBar hintBar_;
    std::vector<ui::Hint> hints_{{KEY_DOWN, tr("Scroll")}, {KEY_B, tr("Back")}};
};

} // namespace

void openSettings()
{
    App::get().scenes().emplace<SettingsScene>();
}

void openAbout()
{
    App::get().scenes().emplace<AboutScene>();
}

} // namespace tz::scenes
