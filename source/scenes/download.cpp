// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#include "scenes/download.hpp"

#include "app/app.hpp"
#include "app/config.hpp"
#include "app/strings.hpp"
#include "core/path.hpp"
#include "core/zip.hpp"
#include "domain/item_ids.hpp"
#include "gfx/draw.hpp"
#include "scenes/errors.hpp"
#include "services/themezer.hpp"
#include "sys/log.hpp"
#include "sys/net.hpp"
#include "sys/sfx.hpp"
#include "ui/overlays.hpp"

namespace tz::scenes
{

namespace
{

constexpr uint64_t kMaxDownload = 32 * 1024 * 1024;

const char* folderFor(ContentKind kind)
{
    switch (kind)
    {
    case ContentKind::Theme:
        return library::kThemesRoot;
    case ContentKind::Splash:
        return library::kSplashesRoot;
    case ContentKind::Badges:
        return library::kBadgesRoot;
    case ContentKind::Unknown:
        break;
    }
    return nullptr;
}

App::Folder appFolderFor(ContentKind kind)
{
    return kind == ContentKind::Theme ? App::Folder::Themes
                                      : (kind == ContentKind::Splash ? App::Folder::Splashes : App::Folder::Badges);
}

catalog::Kind catalogKindFor(ContentKind kind)
{
    return kind == ContentKind::Theme ? catalog::Kind::Themes
                                      : (kind == ContentKind::Splash ? catalog::Kind::Splashes : catalog::Kind::Badges);
}

bool themezerUrl(std::string_view url)
{
    constexpr std::string_view scheme = "https://";
    if (!path::equalsIgnoreCase(url.substr(0, scheme.size()), scheme))
        return false;
    url.remove_prefix(scheme.size());
    const auto host = url.substr(0, url.find_first_of("/?#"));
    constexpr std::string_view suffix = ".themezer.net";
    return path::equalsIgnoreCase(host, "themezer.net") ||
           (host.size() > suffix.size() && host.find_first_of("@:") == std::string_view::npos &&
            path::equalsIgnoreCase(host.substr(host.size() - suffix.size()), suffix));
}

struct DownloadId
{
    std::string canonical;
    std::string legacy;
};

struct Fetched
{
    Saved saved;
    std::shared_ptr<MemoryReader> unsaved;
    DownloadId id;
};

// Write beside the archive first. Keep the previous archive until the new one is in place.
Expected<void> saveFile(FileSystem& sd, const std::string& path, ByteSpan data, bool replace)
{
    const std::string part = path + ".part";
    if (Expected<void> written = sd.writeFile(part, data); !written)
    {
        (void)sd.removeFile(part);
        return written;
    }
    const std::string backup = path + ".old";
    if (replace)
    {
        if (auto moved = sd.rename(path, backup); !moved)
        {
            (void)sd.removeFile(part);
            return moved;
        }
    }
    auto placed = sd.rename(part, path);
    if (replace)
    {
        if (placed)
            (void)sd.removeFile(backup);
        else if (auto restored = sd.rename(backup, path); !restored)
            log::writeError("restore previous download", restored.error());
    }
    if (!placed)
        (void)sd.removeFile(part);
    return placed;
}

// Prefer the exact filename, then a canonical match, then a prefixed archive that names the same item.
Expected<std::optional<DirEntry>> existingDownload(FileSystem& sd, const Fetched& fetched)
{
    auto exact = sd.stat(fetched.saved.path);
    if (exact)
    {
        if (exact->isDirectory)
            return fail(Errc::Busy, "a directory occupies the download filename");
        return std::move(*exact);
    }
    if (exact.error().code != Errc::NotFound)
        return fail(exact.error());
    if (fetched.id.canonical.empty())
        return std::nullopt;

    const auto files = TZ_TRY(sd.list(path::parent(fetched.saved.path)));
    const std::string_view prefix = catalog::themezerPrefix(catalogKindFor(fetched.saved.kind));
    const DirEntry* best = nullptr;
    for (const DirEntry& file : files)
    {
        if (file.isDirectory ||
            !ids::matchesThemezerDownload(file.name, fetched.id.canonical, fetched.id.legacy, prefix))
            continue;
        const bool bare = ids::matchesThemezerDownload(file.name, fetched.id.canonical, {}, {});
        const bool bestBare = best && ids::matchesThemezerDownload(best->name, fetched.id.canonical, {}, {});
        if (!best || (bare && !bestBare) || (bare == bestBare && path::compareIgnoreCase(file.name, best->name) < 0))
            best = &file;
    }
    if (best)
        return *best;
    return std::nullopt;
}

// A file saved anew, not as an update: the version the item update check knew of it no longer holds; the next check
// gives it its first.
Expected<void> forgetVersion(FileSystem& sd, const std::string& path)
{
    auto versions = updates::Versions::load(sd, kItemVersionsPath);
    versions.erase(path);
    if (auto saved = versions.save(sd, kItemVersionsPath); !saved)
        log::writeError("item versions", saved.error());
    return {};
}

void finish(const Saved& saved, const std::function<void(Saved)>& done)
{
    App::get().downloadSaved(saved.path);
    App::get().folderChanged(appFolderFor(saved.kind));
    done(saved);
}

void askToReplace(const Saved& saved, std::shared_ptr<MemoryReader> unsaved, uint64_t originalSize, std::function<void(Saved)> done)
{
    App::get().scenes().emplace<ui::Dialog>(
        gfx::Icon::Download, gfx::color::kPrimaryLight, tr("It's on the SD card already"),
        trf("{}\nReplace it with the download?", saved.path),
        std::vector<ui::DialogButton>{
            {tr("Cancel"), nullptr},
            {tr("Replace"),
             [saved, unsaved, originalSize, done] {
                 App::get().scenes().push(ui::ProgressOverlay::start<Expected<void>>(
                     {tr("Saving it to the SD card"), Lane::Io, false, false, gfx::color::kPrimary},
                     [saved, unsaved, originalSize](ui::TaskProgress&, const CancelToken&) -> Expected<void>
                     {
                         FileSystem& sd = App::get().sd();
                         const DirEntry current = TZ_TRY(sd.stat(saved.path));
                         if (current.isDirectory || current.size != originalSize)
                             return fail(Errc::Busy, "the download changed while asking to replace it");
                         TZ_CHECK(saveFile(sd, saved.path, unsaved->bytes(), true));
                         return forgetVersion(sd, saved.path);
                     },
                     [saved, done](Expected<void> replaced) {
                         if (!replaced)
                         {
                             showError(downloadError(replaced.error()));
                             return;
                         }
                         finish(saved, done);
                     }));
             }},
        });
}

// Downloads the ZIP and identifies the kind and filename before any SD writes.
void fetch(std::string url, std::string title, std::string name, std::string fallbackName,
           const catalog::Item* themezerItem,
           std::function<void(Fetched)> done)
{
    DownloadId id;
    if (themezerItem && themezerItem->hasCanonicalId)
        id = {themezerItem->id, themezerItem->legacyId};

    App::get().scenes().push(ui::ProgressOverlay::start<Expected<Fetched>>(
        {std::move(title), Lane::Network, true, false, gfx::color::kPrimary},
        [url, name, fallbackName, id](ui::TaskProgress& task, const CancelToken& token) -> Expected<Fetched> {
            // the overlay's title says what's downloading; under it, how much of it is in
            net::Request request;
            request.url = url;
            request.accept = {"application/zip", "application/x-zip-compressed", "application/octet-stream"};
            request.maxSize = kMaxDownload;
            request.cancel = &token;
            request.progress = &task.download;
            // for an error report; without the query, which a scanned code's link could carry a token in
            LOG_INFO("download: %s", url.substr(0, url.find('?')).c_str());
            std::unique_ptr<net::Client> client = net::takeClient();
            Expected<net::Response> got = client->get(request);
            net::giveBack(std::move(client));
            net::Response response = TZ_TRY(std::move(got));
            LOG_INFO("download: %zu bytes, %s", response.body.size(), response.contentType.c_str());

            auto reader = std::make_shared<MemoryReader>(std::move(response.body));
            const ZipArchive zip = TZ_TRY(ZipArchive::open(reader));
            std::vector<std::string> files;
            for (const ZipEntry& entry : zip.entries())
                files.push_back(entry.name);
            Fetched fetched;
            fetched.saved.kind = kindOf(files);
            const char* folder = folderFor(fetched.saved.kind);
            if (!folder)
                return fail(Errc::Unsupported, "neither a theme, a splash nor badges");

            const std::string& chosen = !name.empty() ? name : !response.filename.empty() ? response.filename : fallbackName;
            fetched.id = id;
            const auto tag = ids::idInFileName(path::stem(chosen));
            const bool publishedTag = tag && tag->site == ids::Site::Themezer &&
                                      (ids::themezerPublishedId(tag->id) || ids::legacyThemezerPublishedId(tag->id));
            std::string filename;
            if (!id.canonical.empty() || (publishedTag && themezerUrl(url)))
            {
                filename = ids::normalizeThemezerZipFilename(chosen, id.canonical);
                if (id.canonical.empty() && publishedTag)
                {
                    auto headerId = ids::themezerPublishedId(tag->id);
                    if (headerId && ids::matchesThemezerDownload(filename, *headerId, {}, {}))
                        fetched.id.canonical = std::move(*headerId);
                }
            }
            else
            {
                const std::string safe = path::sanitizeFilename(chosen.empty() ? "download" : chosen);
                filename = std::string(path::stem(safe)) + ".zip";
            }
            // A scanned link's name has only the canonical ID. Ask for the legacy one too, so that an older download
            // named by it ("(Themezer-F8)") is found. Without an answer, the canonical ID alone is checked.
            if (!fetched.id.canonical.empty() && id.canonical.empty())
            {
                task.setStatus(tr("Asking Themezer"));
                std::unique_ptr<net::Client> lookupClient = net::takeClient();
                auto found = themezer::findById(*lookupClient, fetched.id.canonical, token);
                net::giveBack(std::move(lookupClient));
                if (found && found->kind == catalogKindFor(fetched.saved.kind) && found->item.hasCanonicalId &&
                    found->item.id == fetched.id.canonical)
                    fetched.id.legacy = std::move(found->item.legacyId);
                else if (!found && found.error().code == Errc::Cancelled)
                    return fail(found.error());
            }
            fetched.saved.path = path::join(folder, filename);
            fetched.saved.size = reader->size();
            fetched.unsaved = std::move(reader);
            return fetched;
        },
        [done](Expected<Fetched> fetched) {
            if (!fetched)
            {
                if (fetched.error().code == Errc::Unsupported)
                    showError({tr("That's not something to install"),
                               tr("The download isn't a theme, a splash screen or a badge set.")});
                else
                    showError(downloadError(fetched.error()));
                return;
            }
            done(std::move(*fetched));
        }));
}

// Scan and save on the same SD worker the startup migration uses, so the two can't race for a destination.
void save(const Fetched& fetched, std::function<void(Saved)> done)
{
    App::get().scenes().push(ui::ProgressOverlay::start<Expected<std::optional<DirEntry>>>(
        {tr("Saving it to the SD card"), Lane::Io, false, false, gfx::color::kPrimary},
        [fetched](ui::TaskProgress&, const CancelToken&) -> Expected<std::optional<DirEntry>> {
            FileSystem& sd = App::get().sd();
            TZ_CHECK(sd.createDirectories(path::parent(fetched.saved.path)));
            auto existing = TZ_TRY(existingDownload(sd, fetched));
            if (existing)
                return existing;
            TZ_CHECK(saveFile(sd, fetched.saved.path, fetched.unsaved->bytes(), false));
            TZ_CHECK(forgetVersion(sd, fetched.saved.path));
            return std::nullopt;
        },
        [fetched, done](Expected<std::optional<DirEntry>> result) {
            if (!result)
            {
                showError(downloadError(result.error()));
                return;
            }
            if (*result)
            {
                Saved target = fetched.saved;
                target.path = path::join(path::parent(target.path), (*result)->name);
                askToReplace(target, fetched.unsaved, (*result)->size, done);
            }
            else
                finish(fetched.saved, done);
        }));
}

// Installs a saved theme or splash as a whole; after() once that's over, however it went. fileName is the download's,
// which tells the site it's from (ids::siteOfFileName()).
void install(const Saved& saved, const std::string& name, std::function<void()> after, std::string fileName = {})
{
    if (fileName.empty())
        fileName = path::filename(saved.path);
    const library::Source source{saved.path, std::move(fileName), true, saved.size};
    if (saved.kind == ContentKind::Theme)
        installTheme(source, name, ThemeMode::Full, [after](bool, library::FileId) {
            if (after)
                after();
        });
    else
        installSplash(source, name, splashes::Screens::Both, [after](bool) {
            if (after)
                after();
        });
}

// Installs a download without keeping it: from a file of the app's own, removed again once the install is over.
void installOnce(const Fetched& fetched, const std::string& name)
{
    Saved once = fetched.saved;
    once.path = kInstallOncePath;
    const std::shared_ptr<MemoryReader> data = fetched.unsaved;
    const auto remove = [] {
        jobs::run(Lane::Io, {}, [](const CancelToken&) { (void)App::get().sd().removeFile(kInstallOncePath); });
    };
    App::get().scenes().push(ui::ProgressOverlay::start<Expected<void>>(
        {trf("Installing {}", name), Lane::Io, false, false, gfx::color::kPrimary},
        [data](ui::TaskProgress&, const CancelToken&) {
            return App::get().sd().writeFile(kInstallOncePath, data->bytes());
        },
        [once, name, remove, fileName = std::string(path::filename(fetched.saved.path))](Expected<void> written) {
            if (!written)
            {
                // a write that failed can leave the file, full size
                remove();
                showError(downloadError(written.error()));
                return;
            }
            install(once, name, remove, fileName);
        }));
}

// A theme or a splash just downloaded: save it, install it without keeping it, or both.
void askWhatToDo(const Fetched& fetched, const std::string& name)
{
    const bool theme = fetched.saved.kind == ContentKind::Theme;
    const std::string folder(path::parent(fetched.saved.path));
    App::get().scenes().emplace<ui::Dialog>(
        theme ? gfx::Icon::Theme : gfx::Icon::Splash, theme ? gfx::accent::kThemes.light : gfx::accent::kSplashes.light,
        trf("{} is downloaded", name),
        tr("What do you want to do?"),
        std::vector<ui::DialogButton>{
            {tr("Cancel"), nullptr, false, KEY_B},
            {tr("Save"),
             [fetched, name, folder] {
                 save(fetched, [name, folder](Saved) {
                     ui::toast(trf("{} is saved in {}", name, folder), ui::ToastKind::Success);
                 });
             },
             false, KEY_Y},
            {tr("Install"), [fetched, name] { installOnce(fetched, name); }, false, KEY_X},
            {tr("Install and save"),
             [fetched, name] { save(fetched, [name](Saved saved) { install(saved, name, nullptr); }); }, false,
             KEY_A},
        });
    sfx::play(sfx::Sound::Done);
}

} // namespace

std::string downloadName(const Saved& saved)
{
    const std::string_view stem = path::stem(path::filename(saved.path));
    const auto download = library::parseDownloadName(stem);
    return download ? download->name : std::string(stem);
}

void downloadToSd(std::string url, std::string title, std::string name, std::string fallbackName,
                  std::function<void(Saved)> done, const catalog::Item* themezerItem)
{
    fetch(std::move(url), std::move(title), std::move(name), std::move(fallbackName), themezerItem, [done](Fetched fetched) { save(fetched, done);
          });
}

void downloadAndAsk(std::string url, std::string title, std::string name, std::string fallbackName,
                    std::string displayName, const catalog::Item* themezerItem)
{
    // Badges are saved as they come: they're installed from the Badges tab, all the sets there together.
    fetch(std::move(url), std::move(title), std::move(name), std::move(fallbackName), themezerItem,
          [displayName](Fetched fetched) {
              const std::string shown = displayName.empty() ? downloadName(fetched.saved) : displayName;
              if (fetched.saved.kind != ContentKind::Badges)
                  askWhatToDo(fetched, shown);
              else
                  save(fetched, [shown](Saved saved) { badgesSaved(saved, shown); });
          });
}

void badgesSaved(const Saved& saved, const std::string& name)
{
    App::get().scenes().emplace<ui::Dialog>(gfx::Icon::Badge, gfx::accent::kBadges.light, trf("{} is saved", name),
                                            trf("{}\nInstall your badges from the Badges tab.", saved.path),
                                            std::vector<ui::DialogButton>{{tr("OK"), nullptr}});
    sfx::play(sfx::Sound::Done);
}

void updateItems(std::vector<updates::Answer> items)
{
    if (items.empty())
        return;
    // Themezer allows 140 downloads an hour from one address, the user's other downloads included
    constexpr size_t kMaxUpdatesPerRun = 100;
    const size_t left = items.size() > kMaxUpdatesPerRun ? items.size() - kMaxUpdatesPerRun : 0;
    items.resize(std::min(items.size(), kMaxUpdatesPerRun));
    struct Result
    {
        std::vector<std::string> updated; // the items' IDs
        bool kinds[std::size(updates::kKinds)] = {};
        size_t failed = 0;
        std::optional<Error> firstError;
        bool limited = false; // Themezer said to wait
        bool cancelled = false;
    };
    const App::ItemUpdates known = App::get().itemUpdates();
    App::get().scenes().push(ui::ProgressOverlay::start<Result>(
        {items.size() == 1 ? trf("Updating {}", items[0].name) : tr("Updating from Themezer"), Lane::Io, true, false,
         gfx::color::kPrimary},
        [items, known](ui::TaskProgress& task, const CancelToken& token) {
            Result result;
            FileSystem& sd = App::get().sd();
            for (size_t i = 0; i < items.size(); ++i)
            {
                const updates::Answer& item = items[i];
                if (token.cancelled())
                {
                    result.cancelled = true;
                    break;
                }
                task.setStatus(trf("{} of {}: {}", std::to_string(i + 1), std::to_string(items.size()), item.name));
                task.download.received = 0;
                task.download.total = 0;
                net::Request request;
                request.url = item.downloadUrl; // marked as an update's: not counted
                request.accept = {"application/zip", "application/x-zip-compressed", "application/octet-stream"};
                request.maxSize = kMaxDownload;
                request.cancel = &token;
                request.progress = &task.download;
                std::unique_ptr<net::Client> client = net::takeClient();
                Expected<net::Response> got = client->get(request);
                net::giveBack(std::move(client));
                if (!got)
                {
                    if (got.error().code == Errc::Cancelled)
                    {
                        result.cancelled = true;
                        break;
                    }
                    if (got.error().code == Errc::Http && got.error().system == 429)
                    {
                        result.limited = true;
                        break;
                    }
                    if (!result.firstError)
                        result.firstError = got.error();
                    ++result.failed;
                    continue;
                }
                auto versions = updates::Versions::load(sd, kItemVersionsPath);
                auto updated = updates::install(sd, item, known.downloads, known.answers, std::move(got->body), versions);
                if (!updated)
                {
                    log::writeError("item update", updated.error());
                    if (!result.firstError)
                        result.firstError = updated.error();
                    ++result.failed;
                    continue;
                }
                LOG_INFO("item update: %s %s in %s", updates::kindName(item.kind), item.id.c_str(), updated->path.c_str());
                for (const std::string& deleted : updated->deleted)
                    LOG_INFO("item update: deleted %s, a copy of %s", deleted.c_str(), item.id.c_str());
                for (const std::string& kept : updated->kept)
                    LOG_INFO("item update: kept %s, a copy of %s: pairs with a folder", kept.c_str(), item.id.c_str());
                if (auto saved = versions.save(sd, kItemVersionsPath); !saved)
                    log::writeError("item versions", saved.error());
                result.updated.push_back(item.id);
                result.kinds[static_cast<size_t>(item.kind)] = true;
            }
            return result;
        },
        [left, total = items.size()](Result result) {
            App::get().itemsUpdated(result.updated);
            for (updates::Kind kind : updates::kKinds)
                if (result.kinds[static_cast<size_t>(kind)])
                    App::get().folderChanged(kind == updates::Kind::Themes     ? App::Folder::Themes
                                             : kind == updates::Kind::Splashes ? App::Folder::Splashes
                                                                               : App::Folder::Badges);
            const size_t notDone = total - result.updated.size() + left;
            if (result.limited || (left && !result.cancelled && !result.failed))
                showError({trn("{} item is updated", "{} items are updated", result.updated.size()),
                           trn("Themezer takes a limited number of downloads an hour. Update the {} other in an hour.",
                               "Themezer takes a limited number of downloads an hour. Update the {} others in an hour.",
                               notDone)});
            else if (result.failed)
                showError(downloadError(*result.firstError));
            else if (!result.updated.empty())
                ui::toast(trn("{} item is updated", "{} items are updated", result.updated.size()),
                          ui::ToastKind::Success);
        }));
}

} // namespace tz::scenes
