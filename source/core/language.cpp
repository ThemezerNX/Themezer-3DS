// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#include "core/language.hpp"

#include <array>

namespace tz
{

namespace
{

struct Language
{
    int number; // CFG_LANGUAGE_*
    const char* code;
    const char* name;
};

// the settings' order: each by its name in English, as the owner of a console finds it
constexpr std::array<Language, 15> kLanguages{{
    {1, "en", "English"},
    {3, "de", "Deutsch"},
    {5, "es", "Español"},
    {2, "fr", "Français"},
    {4, "it", "Italiano"},
    {0, "ja", "日本語"},
    {7, "ko", "한국어"},
    {8, "nl", "Nederlands"},
    {16, "pl", "Polski"},
    {9, "pt", "Português"},
    {10, "ru", "Русский"},
    {17, "tr", "Türkçe"},
    {18, "uk", "Українська"},
    {6, "zh-Hans", "简体中文"},
    {11, "zh-Hant", "繁體中文"},
}};

const Language* find(int language)
{
    for (const Language& entry : kLanguages)
        if (entry.number == language)
            return &entry;
    return nullptr;
}

} // namespace

const char* languageCode(int language)
{
    const Language* entry = find(language);
    return entry ? entry->code : "en";
}

const char* languageName(int language)
{
    const Language* entry = find(language);
    return entry ? entry->name : nullptr;
}

const char* languageKey(int language)
{
    const Language* entry = find(language);
    return entry ? entry->code : "system";
}

std::optional<int> parseLanguage(std::string_view key)
{
    if (key == "system")
        return kSystemLanguage;
    for (const Language& entry : kLanguages)
        if (key == entry.code)
            return entry.number;
    return std::nullopt;
}

int nextLanguage(int language)
{
    for (size_t i = 0; i < kLanguages.size(); ++i)
        if (kLanguages[i].number == language)
            return i + 1 < kLanguages.size() ? kLanguages[i + 1].number : kSystemLanguage;
    return kLanguages.front().number;
}

int shownLanguage(int chosen, int system)
{
    return find(chosen) ? chosen : system;
}

} // namespace tz
