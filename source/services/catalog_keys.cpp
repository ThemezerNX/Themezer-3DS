// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

// The names config.json keeps for a source and an order; apart from catalog.cpp, so the unit tests read config.json
// without the network.

#include "services/catalog.hpp"

namespace tz::catalog
{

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

} // namespace tz::catalog
