// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#include "domain/item_ids.hpp"

#include "core/path.hpp"

#include "core/utf.hpp"

#include <algorithm>
#include <cctype>

namespace tz::ids
{

namespace
{

constexpr size_t kMaxThemezerIdLength = 16;
constexpr size_t kMaxThemePlazaDigits = 9;
constexpr size_t kMaxFilenameBytes = 200;
constexpr std::string_view kThemezerTag = "themezer-";
constexpr std::string_view kZipExtension = ".zip";
constexpr size_t kMinNameBytes = std::string_view("untitled").size();

std::string_view trim(std::string_view text)
{
    constexpr std::string_view kSpace = " \t\r\n";
    const size_t start = text.find_first_not_of(kSpace);
    if (start == std::string_view::npos)
        return {};
    return text.substr(start, text.find_last_not_of(kSpace) - start + 1);
}

bool startsWithThemezerTag(std::string_view text)
{
    return path::equalsIgnoreCase(text.substr(0, kThemezerTag.size()), kThemezerTag);
}

std::string_view zipStem(std::string_view fileName)
{
    if (fileName.size() >= kZipExtension.size() &&
        path::equalsIgnoreCase(fileName.substr(fileName.size() - kZipExtension.size()), kZipExtension))
        fileName.remove_suffix(kZipExtension.size());
    return fileName;
}

std::string themezerTag(std::string_view id)
{
    return "(Themezer-" + std::string(id) + ")";
}

std::string fitDownloadTitle(std::string_view title, size_t available)
{
    std::string cleaned = path::sanitizeFilename(title, std::max(title.size(), kMinNameBytes));
    if (cleaned.size() <= available)
        return cleaned;

    // Keep the title/author separator that the local library uses to name the download.
    for (std::string_view by : {" Theme by ", " Splash by ", " Badge Set by "})
    {
        const size_t at = cleaned.rfind(by);
        if (at == std::string::npos || at == 0)
            continue;
        const std::string author = path::sanitizeFilename(std::string_view(cleaned).substr(at + by.size()));
        const size_t firstCharacter = utf::prefix(author, 1).size();
        if (by.size() + firstCharacter + kMinNameBytes > available)
            continue;
        const std::string name =
            path::sanitizeFilename(std::string_view(cleaned).substr(0, at), available - by.size() - firstCharacter);
        return name + std::string(by) + path::sanitizeFilename(author, available - name.size() - by.size());
    }
    return path::sanitizeFilename(cleaned, available);
}

// The ID and extension have priority when a name from an older server needs shortening.
std::string fitZipName(std::string_view name, std::string suffix, std::string_view tail = {})
{
    if (suffix.size() + tail.size() + kZipExtension.size() + 1 + kMinNameBytes <= kMaxFilenameBytes)
        suffix += tail;
    suffix += kZipExtension;
    if (trim(name).empty())
        return suffix;
    const size_t available = kMaxFilenameBytes - suffix.size() - 1;
    std::string fileName = fitDownloadTitle(name, available);
    fileName += ' ';
    fileName += suffix;
    return fileName;
}

bool isVisibleZipName(std::string_view fileName)
{
    return !fileName.starts_with('.') && fileName.find_first_of("/\\") == std::string_view::npos &&
           path::hasExtension(fileName, "zip");
}

bool hasOtherThemezerTag(std::string_view stem, size_t tagStart)
{
    // A title can itself contain a Themezer tag. Leave archives with more than one possible ID alone.
    for (size_t open = stem.find('('); open != std::string_view::npos; open = stem.find('(', open + 1))
        if (open != tagStart && startsWithThemezerTag(stem.substr(open + 1)))
            return true;
    return false;
}

std::optional<IdInName> themezerDownloadTag(std::string_view fileName)
{
    if (!isVisibleZipName(fileName))
        return std::nullopt;
    const auto stem = zipStem(fileName);
    auto tag = idInFileName(stem);
    if (!tag || tag->site != Site::Themezer || hasOtherThemezerTag(stem, tag->start))
        return std::nullopt;
    return tag;
}

bool is3dsPrefix(std::string_view prefix)
{
    return prefix == "T" || prefix == "S" || prefix == "BS";
}

} // namespace

std::optional<std::string> themezerPublishedId(std::string_view text)
{
    text = trim(text);
    if (text.empty() || text.size() > kMaxThemezerIdLength)
        return std::nullopt;
    if (text.find_first_not_of("0123456789ABCDEFabcdef") != std::string_view::npos)
        return std::nullopt;
    std::string id(text);
    std::transform(id.begin(), id.end(), id.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return id;
}

std::optional<std::string> legacyThemezerPublishedId(std::string_view text)
{
    for (std::string_view prefix : {"BS", "T", "S", "P", "L"})
    {
        if (!path::equalsIgnoreCase(text.substr(0, prefix.size()), prefix))
            continue;
        const auto suffix = text.substr(prefix.size());
        if (suffix == trim(suffix))
            return themezerPublishedId(suffix);
    }
    return std::nullopt;
}

std::optional<std::string> themezerId(std::string_view text)
{
    text = trim(text);
    if (text.empty() || text.size() > kMaxThemezerIdLength + 2)
        return std::nullopt;
    if (auto id = themezerPublishedId(text))
        return id;
    std::string id(text);
    std::transform(id.begin(), id.end(), id.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    if (legacyThemezerPublishedId(id))
        return id;
    if (id.starts_with('R') && id.size() == 6 &&
        id.find_first_not_of("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ") == std::string::npos)
        return id;
    return std::nullopt;
}

std::optional<std::string> themePlazaId(std::string_view text)
{
    std::string_view digits = trim(text);
    if (digits.starts_with('#'))
        digits.remove_prefix(1);
    if (digits.empty() || digits.find_first_not_of("0123456789") != std::string_view::npos)
        return std::nullopt;
    digits.remove_prefix(std::min(digits.find_first_not_of('0'), digits.size()));
    if (digits.empty() || digits.size() > kMaxThemePlazaDigits)
        return std::nullopt;
    return std::string(digits);
}

std::optional<std::string> themePlazaIdInLink(std::string_view url)
{
    url = trim(url);
    for (std::string_view scheme : {"http://", "https://"})
    {
        if (!url.starts_with(scheme))
            continue;
        std::string_view rest = url.substr(scheme.size());
        if (rest.starts_with("www."))
            rest.remove_prefix(4);
        constexpr std::string_view kHost = "themeplaza.art/";
        if (!rest.starts_with(kHost))
            return std::nullopt;
        rest.remove_prefix(kHost.size());
        for (std::string_view section : {"download/", "item/"})
        {
            if (!rest.starts_with(section))
                continue;
            rest.remove_prefix(section.size());
            return themePlazaId(rest.substr(0, rest.find_first_of("/?#")));
        }
        return std::nullopt;
    }
    return std::nullopt;
}

std::optional<Lookup> typedLookup(std::string_view text, Site browseSite)
{
    text = trim(text);
    if (auto id = themePlazaIdInLink(text))
        return Lookup{Site::ThemePlaza, std::move(*id)};
    if (text.starts_with('#') ||
        (browseSite == Site::ThemePlaza && text.find_first_not_of("0123456789") == std::string_view::npos))
    {
        if (auto id = themePlazaId(text))
            return Lookup{Site::ThemePlaza, std::move(*id)};
        return std::nullopt;
    }
    if (auto id = themezerId(text))
        return Lookup{Site::Themezer, std::move(*id)};
    return std::nullopt;
}

std::optional<IdInName> idInFileName(std::string_view fileName)
{
    constexpr size_t kMinThemePlazaDigits = 3; // shortcut: not a copy's "(2)", nor ThemePlaza's first 99 items
    // ThemePlaza names its downloads "<name> by <author> (<id>)": its ID is the first number after the last " by ", so
    // that a year in the title, or a copy's "(2)" or "(2024)" after the ID, is never read as one.
    const size_t by = fileName.rfind(" by ");
    std::optional<IdInName> themezer;
    std::optional<IdInName> themePlaza;
    for (size_t open = fileName.find('('); open != std::string_view::npos; open = fileName.find('(', open + 1))
    {
        const size_t close = fileName.find(')', open);
        if (close == std::string_view::npos)
            break;
        const std::string_view inside = fileName.substr(open + 1, close - open - 1);
        if (inside.size() > kThemezerTag.size() && startsWithThemezerTag(inside))
        {
            const std::string_view written = inside.substr(kThemezerTag.size());
            if (auto id = themezerId(written); id && path::equalsIgnoreCase(*id, written))
                themezer = IdInName{Site::Themezer, std::move(*id), open, close + 1};
        }
        else if (!themePlaza && by != std::string_view::npos && open > by && inside.size() >= kMinThemePlazaDigits &&
                 !inside.starts_with('0'))
        {
            if (auto id = themePlazaId(inside); id && *id == inside)
                themePlaza = IdInName{Site::ThemePlaza, std::move(*id), open, close + 1};
        }
    }
    return themezer ? themezer : themePlaza;
}

std::string normalizeThemezerZipFilename(std::string_view fileName, std::string_view canonicalId)
{
    const auto stem = zipStem(fileName);
    const auto tag = idInFileName(stem);
    const bool tagged = tag && tag->site == Site::Themezer;
    if (const auto canonical = themezerPublishedId(canonicalId))
        return fitZipName(tagged ? stem.substr(0, tag->start) : stem, themezerTag(*canonical));
    if (tagged)
    {
        const auto tail = trim(stem.substr(tag->end));
        const std::string safeTail = tail.empty() ? std::string() : " " + path::sanitizeFilename(tail);
        return fitZipName(stem.substr(0, tag->start), std::string(stem.substr(tag->start, tag->end - tag->start)),
                          safeTail);
    }
    return path::sanitizeFilename(stem, kMaxFilenameBytes - kZipExtension.size()) + std::string(kZipExtension);
}

std::optional<std::string> legacyThemezerDownloadId(std::string_view fileName, std::string_view prefix)
{
    auto tag = themezerDownloadTag(fileName);
    if (!tag || !is3dsPrefix(prefix))
        return std::nullopt;
    if (themezerPublishedId(tag->id))
        return std::string(prefix) + tag->id;
    if (!tag->id.starts_with(prefix) || !legacyThemezerPublishedId(tag->id))
        return std::nullopt;
    return std::move(tag->id);
}

std::string canonicalThemezerDownloadName(std::string_view fileName, std::string_view canonicalId)
{
    const auto tag = themezerDownloadTag(fileName);
    const auto canonical = themezerPublishedId(canonicalId);
    if (!tag || !canonical || tag->id == *canonical ||
        !(themezerPublishedId(tag->id) || tag->id.starts_with('T') || tag->id.starts_with('S') ||
          tag->id.starts_with("BS")))
        return {};
    const auto stem = zipStem(fileName);
    const auto head = stem.substr(0, tag->start);
    const auto tail = stem.substr(tag->end);
    std::string suffix = themezerTag(*canonical);
    if (head.size() + suffix.size() + tail.size() + kZipExtension.size() <= kMaxFilenameBytes)
        return std::string(head) + suffix + std::string(tail) + std::string(kZipExtension);
    return fitZipName(head, std::move(suffix), tail);
}

bool matchesThemezerDownload(std::string_view fileName, std::string_view canonicalId, std::string_view legacyId,
                             std::string_view prefix)
{
    if (!isVisibleZipName(fileName))
        return false;
    const auto canonical = themezerPublishedId(canonicalId);
    const auto stem = zipStem(fileName);
    const auto tag = idInFileName(stem);
    if (!canonical || !tag || tag->site != Site::Themezer || hasOtherThemezerTag(stem, tag->start))
        return false;
    if (tag->id == *canonical || (!legacyId.empty() && path::equalsIgnoreCase(tag->id, legacyId)))
        return true;
    if (!is3dsPrefix(prefix) || !tag->id.starts_with(prefix))
        return false;
    const std::string_view suffix = std::string_view(tag->id).substr(prefix.size());
    return suffix == *canonical || path::equalsIgnoreCase(suffix, legacyId);
}

bool fileNameHasId(std::string_view fileName, Site site, std::string_view id)
{
    const auto found = idInFileName(fileName);
    if (!found || found->site != site || id.empty())
        return false;
    if (path::equalsIgnoreCase(found->id, id))
        return true;
    if (site != Site::Themezer)
        return false;
    // One spelling can have a kind prefix. Preserve exact matching between two legacy IDs.
    if (auto canonical = legacyThemezerPublishedId(found->id))
        return path::equalsIgnoreCase(*canonical, id);
    if (auto canonical = legacyThemezerPublishedId(id))
        return path::equalsIgnoreCase(found->id, *canonical);
    return false;
}

Site siteOfFileName(std::string_view fileName)
{
    const auto found = idInFileName(fileName);
    return found ? found->site : Site::Elsewhere;
}

} // namespace tz::ids
