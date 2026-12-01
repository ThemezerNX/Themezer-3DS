// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#include "domain/download_migration.hpp"

#include "core/path.hpp"
#include "core/zip.hpp"
#include "domain/badges.hpp"
#include "domain/item_ids.hpp"
#include "domain/library.hpp"
#include "domain/splashes.hpp"

#include <algorithm>

namespace tz::library
{

namespace
{

std::string_view prefixForFolder(std::string_view folder)
{
    if (folder == kThemesRoot)
        return "T";
    if (folder == kSplashesRoot)
        return "S";
    if (folder == kBadgesRoot)
        return "BS";
    return {};
}

bool matchesKind(FileSystem& sd, const std::string& source, std::string_view prefix)
{
    auto file = sd.open(source, OpenMode::Read);
    if (!file)
        return false;
    // The central directory identifies the archive without reading or changing its payloads.
    const auto zip = ZipArchive::open(std::shared_ptr<Reader>(std::move(*file)));
    if (!zip)
        return false;
    const auto hasFile = [&](std::string_view name)
    {
        const ZipEntry* entry = zip->find(name);
        return entry && entry->size > 0;
    };
    const bool theme = hasFile("body_LZ.bin");
    const bool splash = hasFile(splashes::kTopName) || hasFile(splashes::kBottomName);
    if (prefix == "T")
        return theme && !splash;
    if (prefix == "S")
        return splash && !theme;
    if (theme || splash)
        return false;
    return std::ranges::any_of(
        zip->entries(),
        [](const ZipEntry& entry)
        {
            const auto name = path::filename(entry.name);
            if (entry.isDirectory() || !entry.size || !path::hasExtension(name, "png") ||
                path::equalsIgnoreCase(name, badges::kSetIconName) || path::equalsIgnoreCase(name, "preview.png"))
                return false;
            return std::ranges::none_of(path::split(entry.name), [](std::string_view part)
                                        { return part.starts_with('.') || path::equalsIgnoreCase(part, "__MACOSX"); });
        });
}

struct NameLess
{
    bool operator()(std::string_view a, std::string_view b) const { return path::compareIgnoreCase(a, b) < 0; }
};

} // namespace

std::vector<LegacyDownload> findLegacyDownloads(FileSystem& sd, std::string_view folder, std::string_view prefix)
{
    if (prefix.empty() || prefix != prefixForFolder(folder))
        return {};
    const auto entries = sd.list(folder);
    if (!entries)
        return {};
    std::vector<LegacyDownload> downloads;
    for (const auto& entry : *entries)
    {
        if (entry.isDirectory || entry.size == 0)
            continue;
        if (auto id = ids::legacyThemezerDownloadId(entry.name, prefix))
            downloads.push_back({entry.name, std::move(*id), entry.size});
    }
    return downloads;
}

size_t migrateLegacyDownloads(FileSystem& sd, std::string_view folder, std::span<const LegacyDownload> downloads,
                              const std::map<std::string, std::string>& canonicalIds, const CancelToken& token)
{
    const auto prefix = prefixForFolder(folder);
    if (prefix.empty() || downloads.empty() || canonicalIds.empty() || token.cancelled())
        return 0;
    const auto entries = sd.list(folder);
    if (!entries)
        return 0;

    // Count both files and planned renames by their FAT names. An ambiguous destination is left for the user.
    std::map<std::string, size_t, NameLess> names;
    for (const auto& entry : *entries)
        ++names[entry.name];
    std::vector<std::pair<const LegacyDownload*, std::string>> renames;
    for (const auto& download : downloads)
    {
        if (ids::legacyThemezerDownloadId(download.fileName, prefix) != download.id)
            continue;
        const auto match = canonicalIds.find(download.id);
        if (match == canonicalIds.end())
            continue;
        // Leave multiple copies of an item alone, including an already canonical copy with another title.
        const auto legacyId = ids::legacyThemezerPublishedId(download.id);
        if (std::ranges::count_if(*entries,
                                  [&](const DirEntry& entry)
                                  {
                                      return !entry.isDirectory &&
                                             ids::matchesThemezerDownload(entry.name, match->second,
                                                                          legacyId.value_or(""), prefix);
                                  }) != 1)
            continue;
        // badges::findSets() names a zip's set by its parsed name, or by its whole stem when that doesn't parse; then a
        // folder of that stem is the same set, which renaming the zip alone would split. Leave such a pair as it is.
        const auto stem = path::stem(download.fileName);
        if (std::ranges::any_of(*entries, [&](const DirEntry& entry)
                                { return entry.isDirectory && path::equalsIgnoreCase(entry.name, stem); }))
            continue;
        std::string name = ids::canonicalThemezerDownloadName(download.fileName, match->second);
        if (name.empty() || path::equalsIgnoreCase(name, download.fileName))
            continue;
        ++names[name];
        renames.emplace_back(&download, std::move(name));
    }

    size_t renamed = 0;
    for (const auto& [download, name] : renames)
    {
        if (token.cancelled())
            break;
        if (names.at(name) != 1)
            continue;
        const std::string source = path::join(folder, download->fileName);
        const auto entry = sd.stat(source);
        if (!entry || entry->isDirectory || entry->size != download->size || !matchesKind(sd, source, prefix))
            continue;
        const std::string target = path::join(folder, name);
        const auto occupied = sd.stat(target);
        if (!occupied && occupied.error().code == Errc::NotFound && !token.cancelled() && sd.rename(source, target))
            ++renamed;
    }
    return renamed;
}

} // namespace tz::library
