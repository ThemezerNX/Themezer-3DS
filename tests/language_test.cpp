// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#include "core/language.hpp"
#include "test.hpp"

#include <string_view>

using namespace tz;

TEST(language_parse)
{
    // every language and System: back from its name in config.json
    int language = kSystemLanguage;
    int count = 0;
    do
    {
        const auto parsed = parseLanguage(languageKey(language));
        REQUIRE(parsed.has_value());
        CHECK(*parsed == language);
        language = nextLanguage(language);
        ++count;
    } while (language != kSystemLanguage && count < 100);
    CHECK(count == 16); // System and fifteen languages
    CHECK(std::string_view(languageKey(kSystemLanguage)) == "system");
    CHECK(*parseLanguage("zh-Hans") == 6);
    CHECK(*parseLanguage("zh-Hant") == 11);
    CHECK(*parseLanguage("en") == 1);
    CHECK(*parseLanguage("pl") == 16);
    CHECK(*parseLanguage("uk") == 18);
}

TEST(language_unknown_is_system)
{
    // a missing or unknown name keeps the default, the console's language
    CHECK(!parseLanguage("").has_value());
    CHECK(!parseLanguage("pt-BR").has_value());
    CHECK(!parseLanguage("EN").has_value());
    CHECK(!parseLanguage("klingon").has_value());
    // a number that isn't a language's, as from a later version, is the console's
    CHECK(shownLanguage(kSystemLanguage, 3) == 3);
    CHECK(shownLanguage(42, 3) == 3);
    CHECK(shownLanguage(6, 3) == 6);
    CHECK(languageName(kSystemLanguage) == nullptr);
    CHECK(std::string_view(languageCode(42)) == "en");
}

TEST(language_order)
{
    CHECK(nextLanguage(kSystemLanguage) == 1); // English first
    CHECK(nextLanguage(1) == 3);               // then Deutsch
    CHECK(nextLanguage(11) == kSystemLanguage); // 繁體中文 last
    CHECK(nextLanguage(42) == 1);
    CHECK(std::string_view(languageName(7)) == "한국어");
    CHECK(std::string_view(languageCode(11)) == "zh-Hant");
    CHECK(nextLanguage(8) == 16); // Nederlands, Polski
    CHECK(nextLanguage(10) == 17); // Русский, Türkçe, Українська
    CHECK(nextLanguage(17) == 18);
    CHECK(std::string_view(languageCode(17)) == "tr");
    CHECK(std::string_view(languageName(16)) == "Polski");
}
