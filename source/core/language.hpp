// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

// The languages the app can be shown in, and the setting that picks one instead of the console's. A language is the
// console's number for it (CFG_LANGUAGE_*, written out here so the host tests don't need libctru), or for one the
// console hasn't got (Polish, Turkish, Ukrainian) a number from 16: past the SMDH's 16 titles, so an item's is English.

#pragma once

#include <optional>
#include <string_view>

namespace tz
{

// the setting's value for the console's own language, the default
constexpr int kSystemLanguage = -1;

// app/strings's code for a console language, the name of its file in romfs/lang ("en" for English and unknown ones)
const char* languageCode(int language);

// The language's name in itself ("Deutsch", "简体中文"), for the settings; nullptr for kSystemLanguage.
const char* languageName(int language);

// The name in config.json: "system", or the language's code.
const char* languageKey(int language);
// nullopt for a name that isn't one: the setting keeps its default
std::optional<int> parseLanguage(std::string_view key);

// The next in the settings' order: the console's, then English, Deutsch... and the console's again.
int nextLanguage(int language);

// The language the app shows: the chosen one, or the console's.
int shownLanguage(int chosen, int system);

} // namespace tz
