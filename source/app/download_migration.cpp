// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#include "domain/download_migration.hpp"

#include "app/app.hpp"
#include "app/config.hpp"
#include "domain/library.hpp"
#include "services/themezer.hpp"
#include "sys/jobs.hpp"
#include "sys/log.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <set>

namespace tz
{

namespace
{

struct DownloadFolder
{
    App::Folder folder;
    catalog::Kind kind;
    const char* path;
};

constexpr std::array kDownloadFolders{
    DownloadFolder{App::Folder::Themes, catalog::Kind::Themes, library::kThemesRoot},
    DownloadFolder{App::Folder::Splashes, catalog::Kind::Splashes, library::kSplashesRoot},
    DownloadFolder{App::Folder::Badges, catalog::Kind::Badges, library::kBadgesRoot},
};

using Downloads = std::array<std::vector<library::LegacyDownload>, kDownloadFolders.size()>;

struct Resolved
{
    std::map<std::string, std::string> canonicalIds;
    bool complete = true; // Themezer answered for every file: found, or not there
};

Resolved resolveDownloadIds(const Downloads& downloads, const CancelToken& token)
{
    net::Client client;
    Resolved resolved;
    auto& canonicalIds = resolved.canonicalIds;
    std::set<std::string_view> checked;
    for (size_t i = 0; i < kDownloadFolders.size(); ++i)
    {
        for (const auto& download : downloads[i])
        {
            if (token.cancelled())
            {
                resolved.complete = false;
                return resolved;
            }
            if (!checked.insert(download.id).second)
                continue;
            auto canonical =
                themezer::canonicalIdForLegacyDownload(client, kDownloadFolders[i].kind, download.id, token);
            if (canonical)
                canonicalIds.emplace(download.id, std::move(*canonical));
            else if (canonical.error().code != Errc::NotFound)
            {
                // Keep any confirmations we already have. Unresolved files are checked again on the next start.
                log::writeError("download name lookup", canonical.error());
                resolved.complete = false;
                return resolved;
            }
        }
    }
    return resolved;
}

// Once a pass was complete, the next starts don't look again; until then (offline, cancelled), every start does.
void markRenamed(FileSystem& sd)
{
    if (auto written = sd.writeFile(kDownloadsRenamedMarker, {}); !written)
        log::writeError("mark downloads renamed", written.error());
}

} // namespace

void App::migrateDownloadNames()
{
    jobs::async(
        Lane::Io,
        [this](const CancelToken& token) -> std::optional<Downloads>
        {
            if (sd().exists(kDownloadsRenamedMarker))
                return std::nullopt;
            Downloads downloads;
            for (size_t i = 0; i < kDownloadFolders.size() && !token.cancelled(); ++i)
            {
                const auto& folder = kDownloadFolders[i];
                downloads[i] = library::findLegacyDownloads(sd(), folder.path, catalog::themezerPrefix(folder.kind));
            }
            if (!token.cancelled() && std::ranges::all_of(downloads, [](const auto& folder) { return folder.empty(); }))
            {
                markRenamed(sd());
                return std::nullopt;
            }
            return downloads;
        },
        [this](std::optional<Downloads> downloads)
        {
            if (!downloads || std::ranges::all_of(*downloads, [](const auto& folder) { return folder.empty(); }))
                return;
            auto pending = std::make_shared<Downloads>(std::move(*downloads));
            jobs::async(
                Lane::Background, [pending](const CancelToken& token) { return resolveDownloadIds(*pending, token); },
                [this, pending](Resolved resolved)
                {
                    if (resolved.canonicalIds.empty() && !resolved.complete)
                        return;
                    jobs::async(
                        Lane::Io,
                        [this, pending, resolved = std::move(resolved)](const CancelToken& token)
                        {
                            std::array<size_t, kDownloadFolders.size()> changed{};
                            for (size_t i = 0; i < kDownloadFolders.size() && !token.cancelled(); ++i)
                                changed[i] = library::migrateLegacyDownloads(sd(), kDownloadFolders[i].path,
                                                                             (*pending)[i], resolved.canonicalIds,
                                                                             token);
                            if (resolved.complete && !token.cancelled())
                                markRenamed(sd());
                            return changed;
                        },
                        [this](const std::array<size_t, kDownloadFolders.size()>& changed)
                        {
                            for (size_t i = 0; i < kDownloadFolders.size(); ++i)
                                if (changed[i])
                                    folderChanged(kDownloadFolders[i].folder);
                        },
                        -10);
                },
                -10);
        },
        -10);
}

} // namespace tz
