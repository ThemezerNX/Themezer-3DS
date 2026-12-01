// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#include "services/themezer.hpp"

#include "core/path.hpp"
#include "domain/item_ids.hpp"

#include <algorithm>
#include <iterator>
#include <jansson.h>
#include <limits>
#include <memory>
#include <optional>

namespace tz::themezer
{

namespace
{

constexpr uint64_t kMaxPageSize = 2 * 1024 * 1024;

struct JsonDelete
{
    void operator()(json_t* json) const { json_decref(json); }
};
using JsonPtr = std::unique_ptr<json_t, JsonDelete>;

using catalog::Item;
using catalog::Kind;
using catalog::Page;

const char* kindPath(Kind kind)
{
    switch (kind)
    {
    case Kind::Themes:
        return "themes";
    case Kind::Splashes:
        return "splashes";
    case Kind::Badges:
        return "badges";
    }
    return "themes";
}

std::optional<Kind> parseKind(std::string_view path)
{
    for (Kind kind : {Kind::Themes, Kind::Splashes, Kind::Badges})
        if (path == kindPath(kind))
            return kind;
    return std::nullopt;
}

std::string_view trim(std::string_view text)
{
    constexpr std::string_view kSpace = " \t\r\n";
    const size_t start = text.find_first_not_of(kSpace);
    if (start == std::string_view::npos)
        return {};
    return text.substr(start, text.find_last_not_of(kSpace) - start + 1);
}

// A string field; "" when it is missing, null or something else.
std::string text(json_t* object, const char* key)
{
    json_t* value = json_object_get(object, key);
    if (!json_is_string(value))
        return {};
    return std::string(json_string_value(value), json_string_length(value));
}

// A count of at least 1, or the fallback when there is none.
int count(json_t* object, const char* key, int fallback)
{
    json_t* value = json_object_get(object, key);
    if (!json_is_number(value))
        return fallback;
    const double number = json_number_value(value);
    if (!(number >= 1)) // NaN too
        return fallback;
    if (number >= std::numeric_limits<int>::max())
        return std::numeric_limits<int>::max();
    return static_cast<int>(number);
}

std::string identifier(json_t* item)
{
    // Older app servers only send the prefixed field. R codes have no published ID.
    json_t* value = json_object_get(item, "id");
    if (json_is_integer(value))
        return std::to_string(json_integer_value(value));
    std::string id(trim(text(item, "id")));
    if (auto canonical = ids::legacyThemezerPublishedId(id))
        return std::move(*canonical);
    return id;
}

std::optional<Item> parseItem(json_t* value)
{
    if (!json_is_object(value))
        return std::nullopt;

    Item item;
    auto canonicalId = ids::themezerPublishedId(text(value, "hexId"));
    item.hasCanonicalId = canonicalId.has_value();
    item.id = canonicalId ? std::move(*canonicalId) : identifier(value);
    item.legacyId = ids::themezerPublishedId(text(value, "legacyHexId")).value_or("");
    item.downloadUrl = text(value, "downloadUrl");
    if (item.id.empty() || item.downloadUrl.empty())
        return std::nullopt;

    // names come with stray spaces at times ("Peelingflesh ")
    item.name = std::string(trim(text(value, "name")));
    item.author = std::string(trim(text(value, "author")));
    item.description = std::string(trim(text(value, "description")));
    item.iconUrl = text(value, "iconUrl");
    item.previewUrl = text(value, "previewUrl");
    item.thumbHash = text(value, "thumbHash");
    item.audioUrl = text(value, "audioUrl");
    item.badgeCount = count(value, "badgeCount", 0);

    std::string_view preferredFilename = trim(text(value, "canonicalFilename"));
    if (preferredFilename.empty())
        preferredFilename = trim(text(value, "filename"));
    std::string filename(preferredFilename);
    // Remote installs use the archive name sent with the download, like their QR links do.
    if (filename.empty() && !item.id.starts_with('R'))
    {
        filename = item.name;
        if (!item.author.empty())
            filename += filename.empty() ? item.author : " by " + item.author;
        if (filename.empty())
            filename = item.id;
    }
    if (!filename.empty())
        item.filename =
            item.id.starts_with('R')
                ? path::sanitizeFilename(
                      path::hasExtension(filename, "zip") ? path::stem(filename) : std::string_view(filename), 196) +
                      ".zip"
                : ids::normalizeThemezerZipFilename(filename, item.hasCanonicalId ? item.id : "");
    return item;
}

} // namespace

std::string pageUrl(Kind kind, int page, std::string_view query, catalog::Order order)
{
    return std::string(kApiUrl) + '/' + kindPath(kind) + "?page=" + std::to_string(page) +
           "&q=" + net::urlEncode(query) + "&sort=" + catalog::orderKey(order);
}

Expected<Page> parsePage(ByteSpan json)
{
    json_error_t error;
    const JsonPtr root(json_loadb(reinterpret_cast<const char*>(json.data()), json.size(), 0, &error));
    if (!root)
        return fail(Errc::InvalidData, std::string("page: ") + error.text);
    json_t* items = json_object_get(root.get(), "items");
    if (!json_is_array(items))
        return fail(Errc::InvalidData, "page without items");

    Page page;
    page.page = count(root.get(), "page", 1);
    // a page past the end (an empty one) still counts as one
    page.pages = std::max(count(root.get(), "pages", 1), page.page);
    page.items.reserve(json_array_size(items));
    size_t index = 0;
    json_t* value = nullptr;
    json_array_foreach(items, index, value)
    {
        if (std::optional<Item> item = parseItem(value))
            page.items.push_back(std::move(*item));
    }
    return page;
}

Expected<Page> fetchPage(net::Client& client, Kind kind, int page, std::string_view query, catalog::Order order,
                         const CancelToken& cancel)
{
    net::Request request;
    request.url = pageUrl(kind, page, query, order);
    request.accept = {"application/json"};
    request.maxSize = kMaxPageSize;
    request.cancel = &cancel;
    const net::Response response = TZ_TRY(client.get(request));
    return parsePage(response.body);
}

Expected<Found> parseLookup(ByteSpan json)
{
    json_error_t error;
    const JsonPtr root(json_loadb(reinterpret_cast<const char*>(json.data()), json.size(), 0, &error));
    if (!root)
        return fail(Errc::InvalidData, std::string("ID lookup: ") + error.text);
    const std::optional<Kind> kind = parseKind(text(root.get(), "kind"));
    if (!kind)
        return fail(Errc::InvalidData, "ID lookup without a kind");
    std::optional<Item> item = parseItem(json_object_get(root.get(), "item"));
    if (!item)
        return fail(Errc::NotFound, "ID lookup without an item");
    return Found{*kind, std::move(*item)};
}

namespace
{

bool notFound(const Expected<net::Response>& result)
{
    return !result && result.error().code == Errc::Http && result.error().system == 404;
}

Expected<Found> lookup(net::Client& client, std::string_view id, const CancelToken& cancel, bool allowQuickIdFallback)
{
    net::Request request;
    const std::string encoded = net::urlEncode(id);
    request.url = std::string(kApiUrl) + "/id/" + encoded;
    request.accept = {"application/json"};
    request.maxSize = 64 * 1024;
    request.cancel = &cancel;
    auto response = client.get(request);
    // Older app servers use the quick ID route for prefixed IDs.
    if (allowQuickIdFallback && notFound(response) && (id.starts_with('T') || id.starts_with('S') || id.starts_with("BS")))
    {
        request.url = std::string(kApiUrl) + "/quickid/" + encoded;
        response = client.get(request);
    }
    if (!response)
        return notFound(response) ? fail(Errc::NotFound, std::string(id)) : fail(response.error());
    return parseLookup(response->body);
}

} // namespace

Expected<Found> findById(net::Client& client, std::string_view id, const CancelToken& cancel)
{
    return lookup(client, id, cancel, true);
}

Expected<std::vector<updates::Answer>> checkUpdates(net::Client& client, std::span<const updates::Query> queries,
                                                    const CancelToken& cancel)
{
    std::vector<updates::Answer> answers;
    for (size_t at = 0; at < queries.size(); at += updates::kMaxItemsPerCheck)
    {
        const auto batch = queries.subspan(at, std::min(updates::kMaxItemsPerCheck, queries.size() - at));
        net::Request request;
        request.url = std::string(kApiUrl) + "/updates";
        request.accept = {"application/json"};
        // about 0.7 KB an answer
        request.maxSize = 512 * 1024;
        request.cancel = &cancel;
        const net::Response response =
            TZ_TRY(client.post(std::move(request), updates::requestBody(batch), "application/json"));
        auto parsed = TZ_TRY(updates::parseAnswers(std::string_view(
            reinterpret_cast<const char*>(response.body.data()), response.body.size())));
        std::ranges::move(parsed, std::back_inserter(answers));
    }
    return answers;
}

} // namespace tz::themezer
