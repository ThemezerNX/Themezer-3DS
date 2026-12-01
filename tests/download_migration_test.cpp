// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#include "domain/download_migration.hpp"
#include "fixtures.hpp"
#include "memory_fs.hpp"
#include "test.hpp"

using namespace tz;

TEST(download_migration_renames_zip_without_changing_it)
{
    test::MemoryFs sd;
    const std::string oldName = "/Themes/Forest Theme by Ana (Themezer-T2E).zip";
    const std::string newName = "/Themes/Forest Theme by Ana (Themezer-1F02E).zip";
    const Bytes archive = test::storedZip({{"Forest/body_LZ.bin", test::themeBody(1)}});
    sd.put(oldName, archive);

    const auto downloads = library::findLegacyDownloads(sd, "/Themes", "T");
    REQUIRE(downloads.size() == 1);
    CHECK_EQ(downloads[0].id, "T2E");
    const std::map<std::string, std::string> ids{{"T2E", "1F02E"}};
    CHECK_EQ(library::migrateLegacyDownloads(sd, "/Themes", downloads, ids, {}), 1u);
    CHECK(!sd.hasFile(oldName));
    REQUIRE(sd.hasFile(newName));
    CHECK_EQ(sd.data(newName), archive);
    // a bare tag is asked about too, in case it is a legacy ID; the canonical one keeps its name
    const auto again = library::findLegacyDownloads(sd, "/Themes", "T");
    REQUIRE(again.size() == 1);
    CHECK_EQ(again[0].id, "T1F02E");
    CHECK_EQ(library::migrateLegacyDownloads(sd, "/Themes", again, {{"T1F02E", "1F02E"}}, {}), 0u);
    CHECK_EQ(library::migrateLegacyDownloads(sd, "/Themes", downloads, ids, {}), 0u);
    CHECK(sd.hasFile(newName));
}

TEST(download_migration_renames_splashes_and_badge_sets)
{
    test::MemoryFs sd;
    sd.put("/Splashes/Blue Splash by Ana (Themezer-SB1).zip", test::storedZip({{"splashbottom.bin", {0x11}}}));
    sd.put("/Badges/Cats Badge Set by Ana (Themezer-BS22).zip", test::storedZip({{"badge.png", {0x22}}}));
    sd.put("/Badges/Metadata only (Themezer-BS33).zip",
           test::storedZip({{"__MACOSX/badge.png", {0x33}}, {"preview.png", {0x44}}}));

    const auto splashes = library::findLegacyDownloads(sd, "/Splashes", "S");
    const auto badges = library::findLegacyDownloads(sd, "/Badges", "BS");
    CHECK_EQ(library::migrateLegacyDownloads(sd, "/Splashes", splashes, {{"SB1", "1AB1"}}, {}), 1u);
    CHECK_EQ(library::migrateLegacyDownloads(sd, "/Badges", badges, {{"BS22", "2D22"}, {"BS33", "2D33"}}, {}), 1u);
    CHECK(sd.hasFile("/Splashes/Blue Splash by Ana (Themezer-1AB1).zip"));
    CHECK(sd.hasFile("/Badges/Cats Badge Set by Ana (Themezer-2D22).zip"));
    CHECK(sd.hasFile("/Badges/Metadata only (Themezer-BS33).zip"));
}

TEST(download_migration_leaves_unverified_files)
{
    test::MemoryFs sd;
    const Bytes archive = test::storedZip({{"body_LZ.bin", test::themeBody(1)}});
    sd.put("/Themes/Unknown (Themezer-T1).zip", archive);
    sd.put("/Themes/Broken (Themezer-T2).zip", {0x42});
    sd.put("/Themes/Wrong content (Themezer-T3).zip", test::storedZip({{"splash.bin", {0x42}}}));
    sd.put("/Themes/Wrong prefix (Themezer-S2).zip", archive);
    sd.put("/Themes/Remote install (Themezer-R12345).zip", archive);
    sd.put("/Themes/ThemePlaza (12345).zip", archive);
    sd.put("/Themes/.Hidden (Themezer-T2).zip", archive);
    sd.put("/Themes/Folder (Themezer-T5).zip/body_LZ.bin", test::themeBody(1));
    const auto downloads = library::findLegacyDownloads(sd, "/Themes", "T");
    CHECK_EQ(downloads.size(), 3u);
    CHECK_EQ(library::migrateLegacyDownloads(sd, "/Themes", downloads, {{"T2", "AA2"}, {"T3", "AA3"}}, {}), 0u);
    CHECK(sd.hasFile("/Themes/Broken (Themezer-T2).zip"));
    CHECK(sd.hasFile("/Themes/Wrong content (Themezer-T3).zip"));
    CHECK(sd.hasFile("/Themes/Unknown (Themezer-T1).zip"));
}

TEST(download_migration_preserves_occupied_or_ambiguous_targets)
{
    test::MemoryFs sd;
    const Bytes archive = test::storedZip({{"body_LZ.bin", test::themeBody(1)}});
    sd.put("/Themes/One (Themezer-T1).zip", archive);
    sd.put("/Themes/one (Themezer-A01).ZIP", {0x55});
    sd.put("/Themes/Two (Themezer-T2).zip", archive);
    sd.put("/Themes/Two (Themezer-A02).zip/Keep", {0x56});
    sd.put("/Themes/Three (Themezer-T3).zip", archive);
    sd.put("/Themes/three (Themezer-T4).ZIP", archive);
    const auto downloads = library::findLegacyDownloads(sd, "/Themes", "T");
    const std::map<std::string, std::string> ids{{"T1", "A01"}, {"T2", "A02"}, {"T3", "A03"}, {"T4", "A03"}};
    CHECK_EQ(library::migrateLegacyDownloads(sd, "/Themes", downloads, ids, {}), 0u);
    for (const auto& download : downloads)
        CHECK(sd.hasFile("/Themes/" + download.fileName));
    CHECK_EQ(sd.data("/Themes/one (Themezer-A01).ZIP"), Bytes{0x55});
    CHECK_EQ(sd.data("/Themes/Two (Themezer-A02).zip/Keep"), Bytes{0x56});
}

TEST(download_migration_rechecks_changed_sources_and_can_retry)
{
    test::MemoryFs sd;
    const std::string fileName = "/Themes/Forest (Themezer-T2).zip";
    const std::string target = "/Themes/Forest (Themezer-1F02).zip";
    sd.put(fileName, test::storedZip({{"body_LZ.bin", test::themeBody(1)}}));
    auto downloads = library::findLegacyDownloads(sd, "/Themes", "T");
    sd.put(fileName, test::storedZip({{"body_LZ.bin", test::themeBody(0, 0x3000)}}));
    const std::map<std::string, std::string> ids{{"T2", "1F02"}};
    CHECK_EQ(library::migrateLegacyDownloads(sd, "/Themes", downloads, ids, {}), 0u);

    downloads = library::findLegacyDownloads(sd, "/Themes", "T");
    CancelToken cancelled;
    cancelled.cancel();
    CHECK_EQ(library::migrateLegacyDownloads(sd, "/Themes", downloads, ids, cancelled), 0u);
    CHECK(sd.hasFile(fileName));
    CHECK_EQ(library::migrateLegacyDownloads(sd, "/Themes", downloads, ids, {}), 1u);
    CHECK(sd.hasFile(target));
}

TEST(download_migration_preserves_duplicate_identities_with_different_titles)
{
    test::MemoryFs sd;
    const Bytes archive = test::storedZip({{"body_LZ.bin", test::themeBody(1)}});
    sd.put("/Themes/First (Themezer-T1).zip", archive);
    sd.put("/Themes/Second (Themezer-T1).zip", archive);
    sd.put("/Themes/Old (Themezer-T2).zip", archive);
    sd.put("/Themes/New (Themezer-A02).zip", archive);
    const auto downloads = library::findLegacyDownloads(sd, "/Themes", "T");
    CHECK_EQ(library::migrateLegacyDownloads(sd, "/Themes", downloads, {{"T1", "A01"}, {"T2", "A02"}}, {}), 0u);
    for (const auto& download : downloads)
        CHECK(sd.hasFile("/Themes/" + download.fileName));
    CHECK_EQ(sd.data("/Themes/New (Themezer-A02).zip"), archive);
}

TEST(download_migration_keeps_a_badge_sets_zip_with_its_folder)
{
    test::MemoryFs sd;
    const std::string zip = "/Badges/Cats Badge Set by Ana (Themezer-BS22).zip";
    sd.put(zip, test::storedZip({{"badge.png", {0x22}}}));
    sd.put("/Badges/Cats Badge Set by Ana (Themezer-BS22)/extra.png", {0x33});

    const auto badges = library::findLegacyDownloads(sd, "/Badges", "BS");
    REQUIRE(badges.size() == 1);
    CHECK_EQ(library::migrateLegacyDownloads(sd, "/Badges", badges, {{"BS22", "2D22"}}, {}), 0u);
    CHECK(sd.hasFile(zip));
}

// The live case: "Galaxy Alpha v1", id 1A2D6, legacyHexId F8 (see item_ids_match_live_legacy_id).
TEST(download_migration_renames_live_legacy_ids_to_canonical)
{
    const Bytes archive = test::storedZip({{"Galaxy/body_LZ.bin", test::themeBody(1)}});
    const std::map<std::string, std::string> answered{{"TF8", "1A2D6"}}; // /id/TF8's "id"
    for (const std::string oldName : {"/Themes/Galaxy Alpha v1 by Jaludex (Themezer-TF8).zip",
                                      "/Themes/Galaxy Alpha v1 by Jaludex (Themezer-F8).zip"})
    {
        test::MemoryFs sd;
        sd.put(oldName, archive);
        const auto downloads = library::findLegacyDownloads(sd, "/Themes", "T");
        REQUIRE(downloads.size() == 1);
        CHECK_EQ(downloads[0].id, "TF8");
        CHECK_EQ(library::migrateLegacyDownloads(sd, "/Themes", downloads, answered, {}), 1u);
        CHECK(!sd.hasFile(oldName));
        REQUIRE(sd.hasFile("/Themes/Galaxy Alpha v1 by Jaludex (Themezer-1A2D6).zip"));
        CHECK_EQ(sd.data("/Themes/Galaxy Alpha v1 by Jaludex (Themezer-1A2D6).zip"), archive);
    }
}

// The owner's card: the old download and the copy the QR scan saved beside it. Both are the item, so both stay.
TEST(download_migration_keeps_both_copies_of_a_legacy_item)
{
    test::MemoryFs sd;
    const Bytes archive = test::storedZip({{"Galaxy/body_LZ.bin", test::themeBody(1)}});
    sd.put("/Themes/Galaxy Alpha v1 by Jaludex (Themezer-F8).zip", archive);
    sd.put("/Themes/Galaxy Alpha v1 Theme by Jaludex (Themezer-1A2D6).zip", archive);
    const auto downloads = library::findLegacyDownloads(sd, "/Themes", "T");
    CHECK_EQ(library::migrateLegacyDownloads(sd, "/Themes", downloads, {{"TF8", "1A2D6"}, {"T1A2D6", "1A2D6"}}, {}),
             0u);
    CHECK(sd.hasFile("/Themes/Galaxy Alpha v1 by Jaludex (Themezer-F8).zip"));
    CHECK(sd.hasFile("/Themes/Galaxy Alpha v1 Theme by Jaludex (Themezer-1A2D6).zip"));
}
