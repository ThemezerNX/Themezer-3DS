// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#pragma once

#include "core/cancel.hpp"
#include "core/io.hpp"

#include <map>
#include <span>

namespace tz::library
{

struct LegacyDownload
{
    std::string fileName;
    std::string id; // the full prefixed ID queried on Themezer
    uint64_t size;
};

// Looks for candidate ZIP names. A missing or unreadable folder is left alone.
std::vector<LegacyDownload> findLegacyDownloads(FileSystem& sd, std::string_view folder, std::string_view prefix);

// Renames ZIPs whose IDs Themezer resolved, checking that the file still matches and that the destination is free.
// The archive contents stay in place. Returns the number of files renamed.
size_t migrateLegacyDownloads(FileSystem& sd, std::string_view folder, std::span<const LegacyDownload> downloads,
                              const std::map<std::string, std::string>& canonicalIds, const CancelToken& token);

} // namespace tz::library
