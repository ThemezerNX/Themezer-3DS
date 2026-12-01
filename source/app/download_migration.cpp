// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#include "domain/download_migration.hpp"

#include "app/app.hpp"
#include "domain/library.hpp"
#include "services/themezer.hpp"
#include "sys/jobs.hpp"
#include "sys/log.hpp"

#include <algorithm>
#include <array>
#include <map>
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

std::map<std::string, std::string> resolveDownloadIds(const Downloads& downloads, const CancelToken& token)
{
    net::Client client;
    std::map<std::string, std::string> canonicalIds;
    std::set<std::string_view> checked;
    for (size_t i = 0; i < kDownloadFolders.size(); ++i)
    {
        for (const auto& download : downloads[i])
        {
            if (token.cancelled())
                return canonicalIds;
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
                return canonicalIds;
            }
        }
    }
    return canonicalIds;
}

} // namespace

void App::migrateDownloadNames()
{
    jobs::async(
        Lane::Io,
        [this](const CancelToken& token)
        {
            Downloads downloads;
            for (size_t i = 0; i < kDownloadFolders.size() && !token.cancelled(); ++i)
            {
                const auto& folder = kDownloadFolders[i];
                downloads[i] = library::findLegacyDownloads(sd(), folder.path, catalog::themezerPrefix(folder.kind));
            }
            return downloads;
        },
        [this](Downloads downloads)
        {
            if (std::ranges::all_of(downloads, [](const auto& folder) { return folder.empty(); }))
                return;
            auto pending = std::make_shared<Downloads>(std::move(downloads));
            jobs::async(
                Lane::Background, [pending](const CancelToken& token) { return resolveDownloadIds(*pending, token); },
                [this, pending](std::map<std::string, std::string> canonicalIds)
                {
                    if (canonicalIds.empty())
                        return;
                    jobs::async(
                        Lane::Io,
                        [this, pending, canonicalIds = std::move(canonicalIds)](const CancelToken& token)
                        {
                            std::array<size_t, kDownloadFolders.size()> changed{};
                            for (size_t i = 0; i < kDownloadFolders.size() && !token.cancelled(); ++i)
                                changed[i] = library::migrateLegacyDownloads(sd(), kDownloadFolders[i].path,
                                                                             (*pending)[i], canonicalIds, token);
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
