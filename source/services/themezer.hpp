// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

// Themezer's catalogue, through the API Themezer serves this app (app/v1):
//   GET <api>/themes|splashes|badges?page=<n>&q=<search>&sort=<order>
//   { "page": 1, "pages": 3, "items": [ { "id", "hexId", "legacyHexId", "name", "author",
//     "description", "iconUrl", "previewUrl",
//     "thumbHash", "downloadUrl", "audioUrl", "filename" } ] }
//   GET <api>/id/<ID>
//   { "kind": "themes" | "splashes" | "badges", "item": { ...as in a page } }, or 404
//   POST <api>/updates (see domain/item_updates.hpp)

#pragma once

#include "domain/item_updates.hpp"

#include "services/catalog.hpp"

#include <optional>
#include <string>

namespace tz::themezer
{

constexpr const char* kApiUrl = "https://3ds.themezer.net/app/v1";

std::string pageUrl(catalog::Kind kind, int page, std::string_view query, catalog::Order order);
// Items without an id or a download URL are left out. InvalidData for anything that isn't such a page.
Expected<catalog::Page> parsePage(ByteSpan json);
Expected<catalog::Page> fetchPage(net::Client& client, catalog::Kind kind, int page, std::string_view query,
                                  catalog::Order order, const CancelToken& cancel);

struct Found
{
    catalog::Kind kind = catalog::Kind::Themes;
    catalog::Item item;
};

// NotFound when Themezer has no public item or available install for that ID.
Expected<Found> parseLookup(ByteSpan json);
Expected<Found> findById(net::Client& client, std::string_view id, const CancelToken& cancel);

// Asks app/v1's update check about the SD card's downloads (see domain/item_updates.hpp), kMaxItemsPerCheck at a
// time. The first request that fails fails the check, as half an answer would pass for the whole.
Expected<std::vector<updates::Answer>> checkUpdates(net::Client& client, std::span<const updates::Query> queries,
                                                    const CancelToken& cancel);

} // namespace tz::themezer
