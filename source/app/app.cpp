// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#include "app/app.hpp"

#include "app/autopilot.hpp"

#include "app/strings.hpp"
#include "app_version.h"
#include "domain/badges.hpp"
#include "gfx/draw.hpp"
#include "gfx/renderer.hpp"
#include "gfx/text.hpp"
#include "scenes/home.hpp"
#include "services/qr.hpp"
#include "services/reporter.hpp"
#include "sys/audio.hpp"
#include "sys/jobs.hpp"
#include "sys/log.hpp"
#include "sys/net.hpp"
#include "sys/session.hpp"
#include "sys/sfx.hpp"
#include "ui/overlays.hpp"

#include <3ds.h>
#include <algorithm>
#include <cstring>
#include <ctime>
#include <string_view>
#ifdef TZ_SHOT
#include "core/image.hpp"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace tz
{

#ifdef TZ_SHOT
namespace
{
// The website's screenshot: both screens as a PNG (the top one over the bottom one), to port 17491 of the computer
// that started the app with 3dslink, once everything on them has loaded.
void sendShot()
{
    const auto png = encodePng(gfx::captureScreens());
    // the sockets are up: the list came over the network
    if (!png || __3dslink_host.s_addr == 0)
        return;
    const int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0)
        return;
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(17491);
    to.sin_addr = __3dslink_host;
    if (connect(sock, reinterpret_cast<sockaddr*>(&to), sizeof(to)) == 0)
    {
        for (size_t sent = 0; sent < png->size();)
        {
            const ssize_t n = send(sock, png->data() + sent, png->size() - sent, 0);
            if (n <= 0)
                break;
            sent += static_cast<size_t>(n);
        }
    }
    close(sock);
}
} // namespace
#endif

namespace
{

struct RegionIds
{
    u32 theme;
    u32 home;
};

// The theme extdata and the HOME Menu's own, by region. Australia uses Europe's HOME Menu.
std::optional<RegionIds> regionIds(u8 region)
{
    switch (region)
    {
    case CFG_REGION_JPN:
        return RegionIds{0x2CC, 0x82};
    case CFG_REGION_USA:
        return RegionIds{0x2CD, 0x8F};
    case CFG_REGION_EUR:
    case CFG_REGION_AUS:
        return RegionIds{0x2CE, 0x98};
    case CFG_REGION_KOR:
        return RegionIds{0x2CF, 0xA9};
    default:
        return std::nullopt; // the Chinese and Taiwanese HOME Menus have no themes
    }
}

// HOME Menu notification: the POWER button was pressed. The HOME Menu opens its power menu, and leaving it with
// "Go to HOME Menu" reloads the theme.
constexpr u32 kPowerButtonNotification = 0x202;

} // namespace

App& App::get()
{
    static App app;
    return app;
}

bool App::init(int argc, char** argv)
{
    log::init();
    appPath_ = argc > 0 ? argv[0] : nullptr;
    homebrew_ = envIsHomebrew();

    romfsInit();
    cfguInit();
    ptmuInit();
    acInit();
    osSetSpeedupEnable(true);
    // the system core runs the music and the camera
    APT_SetAppCpuTimeLimit(30);

    u8 language = CFG_LANGUAGE_EN;
    CFGU_GetSystemLanguage(&language);
    systemLanguage_ = language_ = language;
    loadTranslations(language_);

    auto sd = Archive::openSdmc();
    if (!sd)
    {
        log::writeError("SD card", sd.error());
        return false;
    }
    sd_ = std::move(*sd);
    moveOldAppFolder(*sd_);
    (void)sd_->createDirectories(kAppFolder);
    // the language chosen in the settings, before anything shows a text
    config_ = Config::load(*sd_);
    if (config_.upgraded)
        saveConfig(); // before the music starts: the settings of an older version, with the music turned off once
    startLanguage_ = config_.language;
    language_ = shownLanguage(config_.language, systemLanguage_);
#ifdef TZ_SHOT
    language_ = CFG_LANGUAGE_EN; // the website's screenshot is in English, whatever the console's language
#endif
    if (language_ != systemLanguage_)
        loadTranslations(language_);

    if (!gfx::init(language_))
        return false;
    gfx::loadIcons();
    if (language_ != systemLanguage_ && !gfx::hasLanguageFont())
    {
        // the console's font hasn't got the chosen language's letters: the console's language, as before
        LOG_WARN("language %d: no font for it, back to the console's (%d)", language_, systemLanguage_);
        language_ = systemLanguage_;
        loadTranslations(language_);
    }

    lastSession_ = session::takeLastSession(*sd_, kAppFolder);
    session::begin(*sd_, kAppFolder);
    (void)sd_->removeFile(kInstallOncePath);

    jobs::init();
    // the sounds before the music's thread starts: both take linear memory, and its allocator has no lock
    const bool dsp = audio::init();
    sfx::init();
    sfx::setEnabled(config_.sounds);
    if (dsp && config_.backgroundMusic)
        audio::startBackgroundMusic("romfs:/bgm.bcstm");

    openHomeStorage();
    checkForUpdates();
    checkItemUpdates();
    LOG_INFO("%s %s started", APP_NAME, APP_VERSION);
    return true;
}

void App::openHomeStorage()
{
    jobs::async(
        Lane::Io,
        [](const CancelToken&) {
            auto storage = std::make_shared<HomeStorage>();
            u8 region = 0;
            CFGU_SecureInfoGetRegion(&region);
            const auto ids = regionIds(region);
            if (!ids)
            {
                storage->error = Error{Errc::NotAllowed, 0, "region without themes"};
                return storage;
            }

            auto home = Archive::openExtdata(ids->home);
            if (!home)
            {
                storage->error = home.error();
                return storage;
            }
            storage->home = std::move(*home);

            auto theme = Archive::openExtdata(ids->theme);
            if (!theme && theme.error().code == Errc::NotFound && region != CFG_REGION_KOR)
            {
                // A console that has never had a theme selected has no theme storage yet. It's made the way the
                // HOME Menu would, unless the HOME Menu points at a cached theme (which would then be lost).
                auto save = storage->home->readFile("/SaveData.dat", 0x10000);
                auto saveData = save ? home::SaveData::parse(std::move(*save)) : fail(save.error());
                if (saveData && saveData->selected().type < home::type::kShop && !saveData->shuffle())
                {
                    const Result created = createExtdata(ids->theme, 1000, 1000);
                    LOG_INFO("created theme storage: %08lX", static_cast<unsigned long>(created));
                    theme = Archive::openExtdata(ids->theme);
                }
            }
            if (!theme)
            {
                storage->error = theme.error();
                return storage;
            }
            storage->theme = std::move(*theme);

            if (auto ensured = themes::ensureFiles(*storage->theme, *storage->home); !ensured)
            {
                storage->error = ensured.error();
                return storage;
            }
            if (auto current = themes::readCurrent(*storage->theme, *storage->home))
                storage->atStart = *current;
            return storage;
        },
        [this](std::shared_ptr<HomeStorage> storage) {
            homeStorage_ = std::move(*storage);
            homeStorage_.ready = true;
            if (homeStorage_.error)
                log::writeError("theme storage", *homeStorage_.error);
        });
}

Archive* App::badges(Error* error)
{
    if (!badgeArchive_ && !badgeError_)
    {
        auto archive = Archive::openExtdata(badges::kExtdataId);
        if (!archive && archive.error().code == Errc::NotFound)
        {
            // the HOME Menu makes it the first time badges are used; until then the app makes it
            createExtdata(badges::kExtdataId, 100, 100);
            archive = Archive::openExtdata(badges::kExtdataId);
        }
        if (archive)
        {
            if (auto ensured = badges::ensureFiles(**archive); ensured)
                badgeArchive_ = std::move(*archive);
            else
                badgeError_ = ensured.error();
        }
        else
        {
            badgeError_ = archive.error();
        }
        if (badgeError_)
            log::writeError("badge storage", *badgeError_);
    }
    if (error && badgeError_)
        *error = *badgeError_;
    return badgeArchive_.get();
}

void App::checkForUpdates()
{
    if (!config_.checkForUpdates)
        return;
    const update::InstallKind kind = update::installKind(appPath_);
    jobs::async(
        Lane::Background,
        [kind](const CancelToken& token) {
            net::Client client;
            return update::check(client, kind, token);
        },
        [this](Expected<std::optional<update::Release>> result) {
            if (result && *result)
            {
                update_ = **result;
                ui::toast(trf("Version {} is available: install it from the menu (START)", update_->version),
                          ui::ToastKind::Info);
            }
        });
}

void App::saveConfig()
{
#ifdef TZ_SHOT
    return; // the screenshot build's forced settings (site, tab) never reach the console's own
#endif
    if (auto saved = config_.save(*sd_); !saved)
        log::writeError("settings", saved.error());
}

void App::themeChanged(bool needsRestart)
{
    themeChanged_ = true;
    restartNeeded_ = restartNeeded_ || needsRestart;
}

namespace
{

constexpr std::string_view kSdmc = "sdmc:";

// Luma3DS's homebrew loader, which the Homebrew Launcher also tells what to load next (its loaders/rosalina.c)
Result connectHomebrewLoader(Handle* handle)
{
    return svcConnectToPort(handle, "hb:ldr");
}

// The 3dsx the loader starts the next time, a path on the SD card without "sdmc:".
Result setHomebrewTarget(Handle loader, const char* path)
{
    u32* cmdbuf = getThreadCommandBuffer();
    cmdbuf[0] = IPC_MakeHeader(2, 0, 2);
    cmdbuf[1] = IPC_Desc_StaticBuffer(std::strlen(path) + 1, 0);
    cmdbuf[2] = reinterpret_cast<u32>(path);
    const Result rc = svcSendSyncRequest(loader);
    return R_SUCCEEDED(rc) ? static_cast<Result>(cmdbuf[1]) : rc;
}

// The next 3dsx's arguments: argc, then each argument ending in a NUL, in a buffer of the launcher's size
Result setHomebrewArgv(Handle loader, const char* path)
{
    alignas(4) static char buffer[0x400];
    std::memset(buffer, 0, sizeof(buffer));
    const u32 argc = 1;
    std::memcpy(buffer, &argc, sizeof(argc));
    std::strncpy(buffer + sizeof(argc), path, sizeof(buffer) - sizeof(argc) - 1);
    u32* cmdbuf = getThreadCommandBuffer();
    cmdbuf[0] = IPC_MakeHeader(3, 0, 2);
    cmdbuf[1] = IPC_Desc_StaticBuffer(sizeof(buffer), 1);
    cmdbuf[2] = reinterpret_cast<u32>(buffer);
    const Result rc = svcSendSyncRequest(loader);
    return R_SUCCEEDED(rc) ? static_cast<Result>(cmdbuf[1]) : rc;
}

} // namespace

bool App::canRelaunch() const
{
    if (!homebrew_)
        return true;
    // the loader starts its title again as a 3dsx closes (the run flag), loading what it was told: from 3dslink or
    // another launcher, there's no path on the SD card or no such loader
    if (!appPath_ || !std::string_view(appPath_).starts_with(kSdmc) ||
        !(envGetSystemRunFlags() & RUNFLAG_APTCHAINLOAD))
        return false;
    Handle loader = 0;
    if (R_FAILED(connectHomebrewLoader(&loader)))
        return false;
    svcCloseHandle(loader);
    return true;
}

void App::requestExit(bool relaunch)
{
    if (autopilot::keepsAppOpen())
    {
        LOG_INFO("autopilot: the app would close now; it stays open for the monkey");
        return;
    }
    if (!themeChanged_ && !badgesChanged_)
    {
        if (relaunch && canRelaunch())
            afterExit_ = AfterExit::Relaunch;
        quit_ = true;
        return;
    }

    // asked once at a time, however often HOME is pressed
    if (exitAsked_)
        return;
    exitAsked_ = true;
    const ui::DialogButton cancel{tr("Cancel"), [this] { exitAsked_ = false; }};
    const auto closing = [this](AfterExit after) {
        return [this, after] {
            exitAsked_ = false;
            afterExit_ = after;
            quit_ = true;
        };
    };

    // A 3dsx returns to the Homebrew Launcher, not to the HOME Menu, which then can't reload the theme or the badges;
    // nor can it reload a theme when it's on a basic colour or a shuffle (see themes::Current::restartToShow). Closing
    // without a reboot would show nothing new, so a reboot is the only way out then.
    const bool reboot = restartNeeded_ || homebrew_ || homeStorage_.atStart.restartToShow();
    if (reboot)
    {
        const char* title = tr("Reboot to see your theme?");
        const char* text = tr("The HOME Menu shows your new theme once the console reboots.");
        if (badgesChanged_ && themeChanged_)
        {
            title = tr("Reboot to see your theme and badges?");
            text = tr("The HOME Menu shows your new theme and badges once the console reboots.");
        }
        else if (badgesChanged_)
        {
            title = tr("Reboot to see your badges?");
            text = tr("The HOME Menu shows your new badges once the console reboots.");
        }
        scenes_.emplace<ui::Dialog>(gfx::Icon::Refresh, gfx::color::kPrimaryLight, title, text,
                                    std::vector<ui::DialogButton>{cancel, {tr("Reboot"), closing(AfterExit::Restart)}});
    }
    else
    {
        gfx::Icon icon = gfx::Icon::Theme;
        const char* title = tr("Your new theme is ready");
        const char* text = tr("Close the app to see it. The HOME Menu then asks whether to power off: choose Go to "
                              "HOME Menu there, and it shows your new theme.");
        if (badgesChanged_ && themeChanged_)
        {
            title = tr("Your new theme and badges are ready");
            text = tr("Close the app to see them. The HOME Menu then asks whether to power off: choose Go to HOME Menu "
                      "there, and it shows your new theme and badges.");
        }
        else if (badgesChanged_)
        {
            icon = gfx::Icon::Badge;
            title = tr("Your new badges are ready");
            text = tr("Close the app to see them. The HOME Menu then asks whether to power off: choose Go to HOME Menu "
                      "there, and it shows your new badges.");
        }
        scenes_.emplace<ui::Dialog>(icon, gfx::color::kPrimaryLight, title, text,
                                    std::vector<ui::DialogButton>{cancel, {tr("Close app"), closing(AfterExit::ReloadHome)}});
    }
}

// The last session crashed, froze, stopped on a fatal error or just didn't close: asks once whether to share what it
// left.
void App::offerLastSession()
{
    if (!lastSession_)
        return;
    const report::Report report = std::move(*lastSession_);
    lastSession_.reset();
    // short: a dialog's title is one line
    const char* title = report.errorName == "crash"         ? tr("Themezer crashed")
                        : report.errorName == "freeze"      ? tr("Themezer froze")
                        : report.errorName == "fatal error" ? tr("Themezer stopped on an error")
                                                            : tr("Themezer closed unexpectedly");
    scenes_.emplace<ui::Dialog>(
        gfx::Icon::Warning, gfx::color::kPrimaryLight, title,
        tr("Do you want to share with the developers what happened last time?"),
        std::vector<ui::DialogButton>{{tr("Not now"), nullptr}, {tr("Share"), [report] { report::shareLastSession(report); }}});
}

void App::updateHome()
{
    // HOME is held off while a task writes the system's files, and while a change waits to show: going to the HOME
    // Menu then wouldn't show it, so HOME asks how to close the app instead, as "Close the app" does.
    const bool allowed = !ui::homeHeld() && !themeChanged_ && !badgesChanged_;
    if (aptIsHomeAllowed() != allowed)
        aptSetHomeAllowed(allowed);
    if (!aptCheckHomePressRejected())
        return;
    if (ui::homeHeld())
        ui::toast(tr("Wait a moment: this has to finish first"), ui::ToastKind::Warning);
    else
        requestExit();
}

void App::updateStatus()
{
    const u64 now = osGetTime();
    if (now < nextStatus_)
        return;
    nextStatus_ = now + 1000;

    u8 level = 5;
    if (R_SUCCEEDED(PTMU_GetBatteryLevel(&level)))
        status_.battery = std::min<int>(level, 5);
    u8 charging = 0;
    if (R_SUCCEEDED(PTMU_GetBatteryChargeState(&charging)))
        status_.charging = charging != 0;
    u32 wifi = 0;
    status_.online = R_SUCCEEDED(ACU_GetWifiStatus(&wifi)) && wifi != 0;
    status_.wifi = status_.online ? osGetWifiStrength() : 0;
    const time_t seconds = time(nullptr);
    if (const tm* local = gmtime(&seconds))
    {
        status_.hour = local->tm_hour;
        status_.minute = local->tm_min;
    }
#ifdef TZ_SHOT
    status_.hour = 12; // a neutral time for the website's screenshot
    status_.minute = 0;
#endif
}

void App::shutdown()
{
    saveConfig();
    // what went wrong this time, for a bug report
    if (log::hadErrors() && sd_)
        log::save(kLogPath);
    scenes_ = ui::SceneStack();
    QrScanner::stopDriver(); // the scenes' scanners are gone
    audio::stopBackgroundMusic();
    jobs::shutdown();
    sfx::exit();
    audio::exit();
    net::exit();
    badgeArchive_.reset();
    homeStorage_ = HomeStorage();
    // last: a close that hangs is a freeze too
    session::end();
    sd_.reset();
    gfx::freeIcons();
    gfx::exit();
    acExit();
    ptmuExit();
    cfguExit();
    romfsExit();
}

int App::run(int argc, char** argv)
{
    if (!init(argc, argv))
    {
        // nothing can be shown without the screens or the SD card; say so on the console's own error screen
        errorConf error;
        errorInit(&error, ERROR_TEXT, static_cast<CFG_Language>(systemLanguage_));
        errorText(&error, tr("Themezer couldn't start: the SD card can't be read."));
        errorDisp(&error);
        shutdown();
        return 1;
    }

    scenes_.push(scenes::makeHome());
    offerLastSession();
    autopilot::start();
    ui::InputReader reader;
    u64 last = osGetTime();
    [[maybe_unused]] const u64 started = last;
    while (aptMainLoop() && !quit_)
    {
        const u64 now = osGetTime();
        const float dt = std::clamp(static_cast<float>(now - last) / 1000.0f, 0.0f, 0.1f);
        last = now;
        session::frame();
        updateHome();

        ui::RawInput raw = ui::readHardware();
        autopilot::drive(raw);
        ui::Input input = reader.read(raw, dt);
        jobs::pump(6);
        updateStatus();
        ui::updateToasts(dt);
        scenes_.update(input, dt);
        if (scenes_.empty() || autopilot::quitting())
            break;

        gfx::beginFrame();
        autopilot::frameStarted();
#ifdef TZ_SHOT
        // shortcut: a fixed 30 s for the list, its icons and the blurred backdrop to load; longer on a slow network
        static bool shotSent = false;
        if (!shotSent && osGetTime() - started >= 30000)
        {
            shotSent = true;
            sendShot();
        }
#endif
        gfx::beginScreen(gfx::Screen::Top);
        scenes_.drawTop();
        gfx::beginScreen(gfx::Screen::Bottom);
        scenes_.drawBottom();
        ui::drawToasts();
        gfx::endFrame();
    }

    const AfterExit after = afterExit_;
    if (after == AfterExit::Relaunch)
    {
        // takes effect as APT closes in shutdown()
        Handle loader = 0;
        if (!homebrew_)
            aptSetChainloaderToSelf();
        else if (R_SUCCEEDED(connectHomebrewLoader(&loader)))
        {
            if (R_FAILED(setHomebrewTarget(loader, appPath_ + kSdmc.size())))
                LOG_WARN("the homebrew loader didn't take the app's path");
            // its own argv[0] too, which the loader may have cleared; it starts without when this fails
            else if (R_FAILED(setHomebrewArgv(loader, appPath_)))
                LOG_WARN("the homebrew loader didn't take the app's arguments");
            svcCloseHandle(loader);
        }
    }
    shutdown();
    if (after == AfterExit::Restart)
        APT_HardwareResetAsync();
    else if (after == AfterExit::ReloadHome)
        srvPublishToSubscriber(kPowerButtonNotification, 0);
    return 0;
}

} // namespace tz
