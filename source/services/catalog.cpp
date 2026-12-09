// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#include "services/catalog.hpp"

#include "core/path.hpp"
#include "core/smdh.hpp"
#include "domain/item_ids.hpp"
#include "services/themeplaza.hpp"
#include "services/themezer.hpp"

namespace tz::catalog
{

const char* sourceName(Source source)
{
    return source == Source::ThemePlaza ? "ThemePlaza" : "Themezer";
}

const char* orderKey(Order order)
{
    switch (order)
    {
    case Order::Oldest:
        return "oldest";
    case Order::MostDownloaded:
        return "most-downloaded";
    case Order::LeastDownloaded:
        return "least-downloaded";
    case Order::MostTrending:
        return "most-trending";
    case Order::LeastTrending:
        return "least-trending";
    case Order::Newest:
        break;
    }
    return "newest";
}

std::optional<Order> parseOrder(std::string_view key)
{
    for (Order order : {Order::Newest, Order::Oldest, Order::MostDownloaded, Order::LeastDownloaded, Order::MostTrending,
                        Order::LeastTrending})
        if (key == orderKey(order))
            return order;
    return std::nullopt;
}

const char* sourceKey(Source source)
{
    return source == Source::ThemePlaza ? "themeplaza" : "themezer";
}

std::optional<Source> parseSource(std::string_view key)
{
    for (Source source : {Source::Themezer, Source::ThemePlaza})
        if (key == sourceKey(source))
            return source;
    return std::nullopt;
}

Expected<Page> fetchPage(net::Client& client, Source source, Kind kind, int page, std::string_view query, Order order,
                         const CancelToken& cancel)
{
    if (source == Source::ThemePlaza)
        return themeplaza::fetchPage(client, kind, page, query, cancel);
#ifdef TZ_SHOT
    // the website's screenshot: themes of original art only, the first (selected) with music
    if (kind == Kind::Themes)
    {
        Page shot;
        for (const char* id : {"1B328", "1A2B7", "1AB1F", "1B33F", "1B334", "1B335", "1B339", "1B331", "1B336", "1AB1E"})
            shot.items.push_back(TZ_TRY(themezer::findById(client, id, cancel)).item);
        return shot;
    }
#endif
    return themezer::fetchPage(client, kind, page, query, order, cancel);
}

Expected<Details> fetchDetails(net::Client& client, const Item& item, int language, const CancelToken& cancel)
{
    if (item.detailsUrl.empty())
        return fail(Errc::NotFound, "no details for " + item.id);
    net::Request request;
    request.url = item.detailsUrl;
    request.maxSize = 64 * 1024;
    request.cancel = &cancel;
    const net::Response response = TZ_TRY(client.get(request));
    const Smdh smdh = TZ_TRY(parseSmdh(response.body));
    const SmdhText& text = smdh.title(language);
    Details details;
    details.name = text.name;
    details.author = text.author;
    details.description = text.description;
    details.icon = smdh.largeIcon;
    return details;
}

const char* themezerPrefix(Kind kind)
{
    switch (kind)
    {
    case Kind::Themes:
        return "T";
    case Kind::Splashes:
        return "S";
    case Kind::Badges:
        return "BS";
    }
    return "";
}

bool isDownloadOf(Source source, Kind kind, const Item& item, std::string_view fileName)
{
    if (!path::hasExtension(fileName, "zip"))
        return false;
    // By the ID first, which stays when a site changes how it names the rest.
    const bool matchesId = source == Source::Themezer ? ids::matchesThemezerDownload(fileName, item.id, item.legacyId, themezerPrefix(kind))
                               : ids::fileNameHasId(path::stem(fileName), ids::Site::ThemePlaza, item.id);
    return matchesId ||
           (!item.filename.empty() && path::equalsIgnoreCase(fileName, item.filename));
}

} // namespace tz::catalog
