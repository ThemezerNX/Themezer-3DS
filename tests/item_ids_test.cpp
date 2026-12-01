// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#include "domain/item_ids.hpp"
#include "test.hpp"

using namespace tz;

TEST(item_ids_themezer)
{
    CHECK_EQ(ids::themezerId("T1ED69").value_or(""), std::string("T1ED69"));
    CHECK_EQ(ids::themezerId("  t1ed69 ").value_or(""), std::string("T1ED69"));
    CHECK_EQ(ids::themezerId("S1EBAA").value_or(""), std::string("S1EBAA"));
    CHECK_EQ(ids::themezerId("bs1b98f").value_or(""), std::string("BS1B98F"));
    CHECK_EQ(ids::themezerId("bsabcdef0123456789").value_or(""), std::string("BSABCDEF0123456789"));
    CHECK(!ids::themezerId("").has_value());
    CHECK_EQ(ids::themezerId("152151").value_or(""), std::string("152151"));
    CHECK_EQ(ids::themezerId("abc").value_or(""), std::string("ABC"));
    CHECK_EQ(ids::themezerId("tabc").value_or(""), std::string("TABC"));
    CHECK_EQ(ids::themezerId("rQ1w2e").value_or(""), std::string("RQ1W2E"));
    CHECK(!ids::themezerId("R1234").has_value());
    CHECK(!ids::themezerId("THEME").has_value());
    CHECK(!ids::themezerId("T1ED6G").has_value());
    CHECK(!ids::themezerId("T 1ED69").has_value());
    CHECK(!ids::themezerId("T1ED69T1ED69T1ED69").has_value());
}

TEST(item_ids_typed_lookup)
{
    using ids::Site;
    const auto themezerNumeric = ids::typedLookup(" 152151 ", Site::Themezer);
    REQUIRE(themezerNumeric.has_value());
    CHECK(themezerNumeric->site == Site::Themezer);
    CHECK_EQ(themezerNumeric->id, std::string("152151"));

    const auto plazaNumeric = ids::typedLookup(" 152151 ", Site::ThemePlaza);
    REQUIRE(plazaNumeric.has_value());
    CHECK(plazaNumeric->site == Site::ThemePlaza);
    CHECK_EQ(plazaNumeric->id, std::string("152151"));

    const auto plazaExplicit = ids::typedLookup("#00152151", Site::Themezer);
    REQUIRE(plazaExplicit.has_value());
    CHECK(plazaExplicit->site == Site::ThemePlaza);
    CHECK_EQ(plazaExplicit->id, std::string("152151"));

    const auto linked = ids::typedLookup("https://themeplaza.art/item/152151", Site::Themezer);
    REQUIRE(linked.has_value());
    CHECK(linked->site == Site::ThemePlaza);
    CHECK_EQ(linked->id, std::string("152151"));

    for (const char* id : {"1ED69", "T1ED69", "BS1B98F", "RZ12YX"})
    {
        const auto explicitThemezer = ids::typedLookup(id, Site::ThemePlaza);
        REQUIRE(explicitThemezer.has_value());
        CHECK(explicitThemezer->site == Site::Themezer);
        CHECK_EQ(explicitThemezer->id, std::string(id));
    }
    CHECK(!ids::typedLookup("0", Site::ThemePlaza));
    CHECK(!ids::typedLookup("#ABC", Site::Themezer));
}

TEST(item_ids_themeplaza)
{
    CHECK_EQ(ids::themePlazaId("152151").value_or(""), std::string("152151"));
    CHECK_EQ(ids::themePlazaId(" #00152151 ").value_or(""), std::string("152151"));
    CHECK(!ids::themePlazaId("0").has_value());
    CHECK(!ids::themePlazaId("T1ED69").has_value());
    CHECK(!ids::themePlazaId("15 2151").has_value());
    CHECK(!ids::themePlazaId("1234567890").has_value());

    CHECK_EQ(ids::themePlazaIdInLink("https://themeplaza.art/download/152151").value_or(""), std::string("152151"));
    CHECK_EQ(ids::themePlazaIdInLink("http://www.themeplaza.art/item/12?x=1").value_or(""), std::string("12"));
    CHECK_EQ(ids::themePlazaIdInLink("http://themeplaza.art/download/152151/preview").value_or(""),
             std::string("152151"));
    CHECK(!ids::themePlazaIdInLink("https://themezer.net/3ds/themes/T1ED69").has_value());
    CHECK(!ids::themePlazaIdInLink("https://themeplaza.art.evil.example/download/1").has_value());
    CHECK(!ids::themePlazaIdInLink("https://themeplaza.art/user/152151").has_value());
    CHECK(!ids::themePlazaIdInLink("152151").has_value());
}

TEST(item_ids_in_file_names)
{
    // Themezer's tag and ThemePlaza's, wherever the rest of the name puts them, in any case
    CHECK(ids::fileNameHasId("Mario Theme by mira (Themezer-T1ED69)", ids::Site::Themezer, "T1ED69"));
    CHECK(ids::fileNameHasId("mario (themezer-t1ed69) (2)", ids::Site::Themezer, "T1ED69"));
    CHECK(ids::fileNameHasId("(Themezer-T1ED69) Mario by someone new", ids::Site::Themezer, "T1ED69"));
    CHECK(ids::fileNameHasId("Mario by mira (152151)", ids::Site::ThemePlaza, "152151"));
    CHECK(ids::fileNameHasId("Mario by mira (152151) (2)", ids::Site::ThemePlaza, "152151"));
    CHECK(ids::fileNameHasId("Mario (Themezer-T1ED69)", ids::Site::Themezer, "1ED69"));
    CHECK(ids::fileNameHasId("Mario (Themezer-1ED69)", ids::Site::Themezer, "t1ed69"));
    CHECK(ids::fileNameHasId("Mario (Themezer-BSABCD)", ids::Site::Themezer, "ABCD"));
    CHECK(!ids::fileNameHasId("Mario (Themezer-T1ED69)", ids::Site::Themezer, "S1ED69"));
    CHECK(!ids::fileNameHasId("Mario (152151)", ids::Site::Themezer, "152151"));
    CHECK(!ids::fileNameHasId("Mario (Themezer-152151)", ids::Site::ThemePlaza, "152151"));
    // a longer or another ID, a bare one, or none
    CHECK(!ids::fileNameHasId("Mario (Themezer-T1ED690)", ids::Site::Themezer, "T1ED69"));
    CHECK(!ids::fileNameHasId("Mario (Themezer-T1ED6)", ids::Site::Themezer, "T1ED69"));
    CHECK(!ids::fileNameHasId("Mario T1ED69", ids::Site::Themezer, "T1ED69"));
    CHECK(!ids::fileNameHasId("Mario (1521510)", ids::Site::ThemePlaza, "152151"));
    CHECK(!ids::fileNameHasId("Mario (Themezer-T1ED69)", ids::Site::Themezer, ""));
}

TEST(item_ids_site_of_file_name)
{
    // the names the sites give their downloads
    CHECK(ids::siteOfFileName("Korn Theme by isaac-rizzi (Themezer-T1ED6C).zip") == ids::Site::Themezer);
    CHECK(ids::siteOfFileName("korn (THEMEZER-t1ed6c).zip") == ids::Site::Themezer);
    CHECK(ids::siteOfFileName("Sasuke eyes by tvpiv (144651).zip") == ids::Site::ThemePlaza);
    // anything else, as far as the app can tell
    CHECK(ids::siteOfFileName("download.zip") == ids::Site::Elsewhere);
    CHECK(ids::siteOfFileName("Mario (2).zip") == ids::Site::Elsewhere); // a copy's number, not an ID
    CHECK(ids::siteOfFileName("Mario (#144651).zip") == ids::Site::Elsewhere);
    CHECK(ids::siteOfFileName("Mario (v2).zip") == ids::Site::Elsewhere);
    CHECK(ids::siteOfFileName("Mario (.zip") == ids::Site::Elsewhere);
}

TEST(item_ids_id_in_file_name)
{
    // where it is, so that the name and the author can be read from before it
    const auto themezer = ids::idInFileName("Korn Theme by isaac-rizzi (themezer-t1ed6c) (2)");
    REQUIRE(themezer.has_value());
    CHECK(themezer->site == ids::Site::Themezer);
    CHECK_EQ(themezer->id, std::string("T1ED6C"));
    CHECK_EQ(themezer->start, size_t(26));
    CHECK_EQ(themezer->end, size_t(43));
    // the last number of ThemePlaza's size, after one in the name and before a copy's
    const auto plaza = ids::idInFileName("Pokemon (2023) by someone (152151) (2)");
    REQUIRE(plaza.has_value());
    CHECK(plaza->site == ids::Site::ThemePlaza);
    CHECK_EQ(plaza->id, std::string("152151"));
    // Themezer's tag over a number in the name
    const auto song = ids::idInFileName("Song (2023) Theme by x (Themezer-T1ED69)");
    REQUIRE(song.has_value());
    CHECK_EQ(song->id, std::string("T1ED69"));
    // Themezer's plain hexadecimal ID, without its kind's letters
    const auto plain = ids::idInFileName("Korn Theme by isaac-rizzi (Themezer-1ed6c)");
    REQUIRE(plain.has_value());
    CHECK(plain->site == ids::Site::Themezer);
    CHECK_EQ(plain->id, std::string("1ED6C"));
    CHECK(ids::fileNameHasId("Korn Theme by isaac-rizzi (Themezer-1ED6C)", ids::Site::Themezer, "1ed6c"));
    CHECK(ids::siteOfFileName("Korn (Themezer-123456).zip") == ids::Site::Themezer);
    // not an ID: a bad quick ID, padding, a leading zero, too few or too many digits
    for (const char* name : {"Mario (Themezer-)", "Mario (Themezer-T1ED6G)", "Mario (Themezer-1ED6G)",
                             "Mario (Themezer- T1)", "Mario (Themezer-THEME)", "Mario (0152151)",
                             "Mario (12)", "Mario (1234567890)", "Mario ( 152151)", "Mario"})
        CHECK(!ids::idInFileName(name).has_value());
}

TEST(item_ids_normalize_themezer_zip_filename)
{
    CHECK_EQ(ids::normalizeThemezerZipFilename("Mario Theme by mira (Themezer-T34).ZIP", "1ed69"),
             std::string("Mario Theme by mira (Themezer-1ED69).zip"));
    CHECK_EQ(ids::normalizeThemezerZipFilename("Mario Theme by mira", "1ED69"),
             std::string("Mario Theme by mira (Themezer-1ED69).zip"));
    CHECK_EQ(ids::normalizeThemezerZipFilename("Mario (Themezer-RQ1w2e) (2).zip"),
             std::string("Mario (Themezer-RQ1w2e) (2).zip"));
    CHECK_EQ(ids::normalizeThemezerZipFilename("Mario (152151).zip"), std::string("Mario (152151).zip"));
    CHECK_EQ(ids::normalizeThemezerZipFilename("Mario: The Theme"), std::string("Mario- The Theme.zip"));

    std::string longName = "A";
    for (int i = 0; i < 100; ++i)
        longName += "é";
    const std::string normalized = ids::normalizeThemezerZipFilename(longName + " (Themezer-T34).zip", "ABC123");
    CHECK_EQ(normalized, longName.substr(0, 177) + " (Themezer-ABC123).zip");
    CHECK(normalized.size() <= 200);
    CHECK(ids::normalizeThemezerZipFilename(longName + " (Themezer-SB3).zip").ends_with(" (Themezer-SB3).zip"));
    const std::string badges =
        ids::normalizeThemezerZipFilename(longName + " Badge Set by creator (Themezer-BS12).zip", "ABC123");
    CHECK(badges.ends_with(" Badge Set by c (Themezer-ABC123).zip"));
    CHECK(badges.size() <= 200);
}

TEST(item_ids_legacy_themezer_download)
{
    CHECK_EQ(ids::legacyThemezerDownloadId("Mario (themezer-t34) (2).ZIP", "T").value_or(""), std::string("T34"));
    CHECK_EQ(ids::legacyThemezerDownloadId("Boot (Themezer-S5).zip", "S").value_or(""), std::string("S5"));
    CHECK_EQ(ids::legacyThemezerDownloadId("Badge (Themezer-BS12).zip", "BS").value_or(""), std::string("BS12"));
    for (const char* name :
         {".Mario (Themezer-T34).zip", "Folder/Mario (Themezer-T34).zip", "Mario (Themezer-T34).zip.part",
          "Mario (Themezer-T34).txt", "Mario (Themezer-T34) (Themezer-T56).zip", "Mario (Themezer-T34) (Themezer-).zip",
          "Mario (Themezer-T34) (Themezer-56).zip", "Mario (Themezer-S34).zip", "Mario (Themezer-P34).zip",
          "Mario (Themezer-L34).zip", "Mario (Themezer-RQ1W2E).zip", "Mario (Themezer-34).zip", "Mario (234).zip"})
        CHECK(!ids::legacyThemezerDownloadId(name, "T"));
    CHECK(!ids::legacyThemezerDownloadId("Mario (Themezer-P34).zip", "P"));

    CHECK_EQ(ids::canonicalThemezerDownloadName("Mario (themezer-t34) (2).ZIP", "1ed69"),
             std::string("Mario (Themezer-1ED69) (2).zip"));
    CHECK_EQ(ids::canonicalThemezerDownloadName("Mario (Themezer-T34).zip", "T1ED69"), std::string());
    CHECK_EQ(ids::canonicalThemezerDownloadName("Mario (Themezer-1ED69).zip", "1ED69"), std::string());
    CHECK_EQ(ids::canonicalThemezerDownloadName("Mario (Themezer-RQ1W2E).zip", "1ED69"), std::string());
    const std::string overlength = std::string(180, 'x') + " (Themezer-T34) (2).zip";
    const std::string renamed = ids::canonicalThemezerDownloadName(overlength, "ABC123");
    CHECK_EQ(renamed.size(), size_t(200));
    CHECK(renamed.ends_with(" (Themezer-ABC123) (2).zip"));
}

TEST(item_ids_matches_themezer_download)
{
    CHECK(ids::matchesThemezerDownload("Old name (Themezer-1ED69) (2).zip", "1ed69", "34", "T"));
    CHECK(ids::matchesThemezerDownload("Old name (Themezer-T1ED69).zip", "1ED69", "", "T"));
    CHECK(ids::matchesThemezerDownload("Old name (Themezer-T34).zip", "1ED69", "34", "T"));
    CHECK(ids::matchesThemezerDownload("Old name (Themezer-BSAB).zip", "1ED69", "ab", "BS"));
    for (const char* name :
         {"Old name (Themezer-34).zip", "Old name (Themezer-S34).zip", "Old name (Themezer-T34).zip.part",
          "Old name (Themezer-RQ1W2E).zip", "Old name (234).zip", "Old name (Themezer-T56) (Themezer-T34).zip",
          "Old name (Themezer-T34) (Themezer-T56).zip", "Old name (Themezer-T34) (Themezer-1ED69).zip",
          "Old name (Themezer-1ED69) (Themezer-T34).zip"})
        CHECK(!ids::matchesThemezerDownload(name, "1ED69", "34", "T"));
    CHECK(!ids::matchesThemezerDownload("Old name (Themezer-T34).zip", "", "34", "T"));
}
