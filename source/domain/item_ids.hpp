// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

// The IDs people type or scan for an item on Themezer or ThemePlaza.

#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace tz::ids
{

// Themezer IDs in capitals, with surrounding spaces removed. The install parser accepts bare IDs,
// known kind prefixes and R codes. The legacy helper returns the hex suffix of a prefixed published ID.
std::optional<std::string> themezerId(std::string_view text);
std::optional<std::string> themezerPublishedId(std::string_view text);
std::optional<std::string> legacyThemezerPublishedId(std::string_view text);

// A ThemePlaza ID as typed: digits only ("152151", or "#152151"), without leading zeros.
std::optional<std::string> themePlazaId(std::string_view text);

enum class Site
{
    Themezer,
    ThemePlaza,
    Elsewhere,
};

struct Lookup
{
    Site site;
    std::string id;
};

// Explicit ThemePlaza references always use ThemePlaza. The browse site decides where to look for digits alone.
std::optional<Lookup> typedLookup(std::string_view text, Site browseSite);

// The ID a file's name carries the way the sites name their downloads, "<name> Theme by <author> (Themezer-T1ED69)"
// and "<name> by <author> (152151)": Themezer's tag in any case, with a quick ID or the plain hexadecimal one
// ("(Themezer-1ED69)"), anywhere in the name so that a download is recognised whatever the rest of its name is, the
// last one; or ThemePlaza's 3 to 9 digits, the first after the last " by ", so that a copy's "(2)" or "(2024)" after it
// doesn't count. Themezer's over a number. Every reading of a file's name goes through this.
struct IdInName
{
    Site site = Site::Elsewhere;
    std::string id;   // as the filename writes it: "1ED69", "T1ED69", "152151"
    size_t start = 0; // the tag's place in the name, "(" to ")"
    size_t end = 0;
};
std::optional<IdInName> idInFileName(std::string_view fileName);

// Makes a FAT-safe ZIP name within the 200-byte limit, keeping the identifying tag when shortening it.
// A supplied canonical ID replaces any existing Themezer tag.
std::string normalizeThemezerZipFilename(std::string_view fileName, std::string_view canonicalId = {});

// The ID to ask Themezer about for a ZIP in this 3DS folder ("T", "S" or "BS"): its prefixed ID ("TF8"), or for a bare
// one, the folder's prefix and it ("(Themezer-F8)" gives "TF8"). Before 2026-07-31 Themezer named 3DS downloads
// "<name> by <author> (Themezer-<legacy hex>)", and only a prefixed lookup resolves a legacy ID.
std::optional<std::string> legacyThemezerDownloadId(std::string_view fileName, std::string_view prefix);

// Replaces a ZIP's prefixed or bare tag with its confirmed canonical ID, preserving the rest of its name when it fits.
// Returns an empty string if the ZIP or canonical ID cannot be identified, or the tag is the canonical ID already.
std::string canonicalThemezerDownloadName(std::string_view fileName, std::string_view canonicalId);

// Matches a published Themezer ZIP by its canonical or legacy ID, bare or with its kind's prefix. Legacy IDs are unique
// within a kind and lower than every canonical ID, so neither ever names another item of the kind.
bool matchesThemezerDownload(std::string_view fileName, std::string_view canonicalId, std::string_view legacyId,
                             std::string_view prefix);

// Whether a file's name carries this item's ID (see idInFileName()).
bool fileNameHasId(std::string_view fileName, Site site, std::string_view id);
// Where an item's file is from, by its name (see idInFileName()): elsewhere when it carries no ID.
Site siteOfFileName(std::string_view fileName);

// The ID in a link to one of ThemePlaza's items ("https://themeplaza.art/download/152151", ".../item/152151").
std::optional<std::string> themePlazaIdInLink(std::string_view url);

} // namespace tz::ids
