// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#include "domain/item_updates.hpp"
#include "fixtures.hpp"
#include "memory_fs.hpp"
#include "test.hpp"

#include <algorithm>

using namespace tz;
using updates::Kind;

namespace
{

Bytes themeZip(uint8_t fill = 0)
{
    return test::storedZip({{"Galaxy/body_LZ.bin", test::themeBody(1, 0x2000, fill)}});
}

updates::Answer answer(Kind kind, std::string asked, std::string id, std::string filename, bool newer = false,
                       int64_t updatedAt = 1764512345678, std::string legacyId = {})
{
    updates::Answer a;
    a.kind = kind;
    a.asked = std::move(asked);
    a.id = std::move(id);
    a.legacyId = std::move(legacyId);
    a.filename = std::move(filename);
    a.newer = newer;
    a.updatedAt = updatedAt;
    a.downloadUrl = "https://3ds.themezer.net/app/v1/themes/" + a.id + "/download?src=update";
    return a;
}

const std::string kGalaxy = "Galaxy Alpha v1 Theme by Jaludex (Themezer-1A2D6).zip";

std::vector<updates::Download> allDownloads(FileSystem& sd)
{
    std::vector<updates::Download> all;
    for (Kind kind : updates::kKinds)
        for (auto& download : updates::findDownloads(sd, kind))
            all.push_back(std::move(download));
    return all;
}

} // namespace

TEST(item_updates_find_downloads)
{
    test::MemoryFs sd;
    const Bytes archive = themeZip();
    sd.put("/Themes/Galaxy Alpha v1 by Jaludex (Themezer-F8).zip", archive);
    sd.put("/Themes/Old (Themezer-t34) (2).zip", archive);
    sd.put("/Themes/New Theme by x (Themezer-1A2D6).zip", archive);
    for (const char* name : {"/Themes/Wrong prefix (Themezer-S2).zip", "/Themes/Remote (Themezer-R12345).zip",
                             "/Themes/ThemePlaza by x (12345).zip", "/Themes/.Hidden (Themezer-T2).zip",
                             "/Themes/Two (Themezer-T2) (Themezer-T3).zip", "/Themes/Folder (Themezer-T5).zip/x"})
        sd.put(name, archive);
    sd.put("/Themes/Empty (Themezer-T6).zip", {});
    sd.put("/Badges/Set Badge Set by x (Themezer-BS22).zip", {0x1});

    const auto themes = updates::findDownloads(sd, Kind::Themes);
    REQUIRE(themes.size() == 3);
    std::vector<std::string> ids;
    for (const auto& download : themes)
        ids.push_back(download.id);
    std::ranges::sort(ids);
    CHECK(ids == (std::vector<std::string>{"1A2D6", "F8", "T34"}));
    const auto badges = updates::findDownloads(sd, Kind::Badges);
    REQUIRE(badges.size() == 1);
    CHECK_EQ(badges[0].id, "BS22");
    CHECK(updates::findDownloads(sd, Kind::Splashes).empty());
}

TEST(item_updates_versions)
{
    auto versions = updates::Versions::parse("1764512345678\t/Themes/A (Themezer-1A2D6).zip\n"
                                             "bad line\n12\t\n-5\t/Themes/B.zip\n7x\t/Themes/C.zip\n"
                                             "42\t/Splashes/S (Themezer-25).zip\n9007199254740992\t/Themes/Unsafe.zip\n1.5\t/Themes/F.zip\n");
    CHECK_EQ(versions.get("/themes/a (themezer-1a2d6).ZIP").value_or(0), int64_t(1764512345678));
    CHECK_EQ(versions.get("/Splashes/S (Themezer-25).zip").value_or(0), int64_t(42));
    CHECK(!versions.get("/Themes/B.zip"));
    CHECK(!versions.get("/Themes/C.zip"));
    CHECK(!versions.get("/Themes/Unsafe.zip")); // past a safe integer: Themezer would drop the item
    CHECK(!versions.get("/Themes/F.zip"));
    versions.move("/Themes/A (Themezer-1A2D6).zip", "/Themes/A2.zip");
    CHECK(!versions.get("/Themes/A (Themezer-1A2D6).zip"));
    CHECK_EQ(versions.get("/Themes/A2.zip").value_or(0), int64_t(1764512345678));
    versions.erase("/Splashes/S (Themezer-25).zip");
    CHECK_EQ(versions.text(), std::string("1764512345678\t/Themes/A2.zip\n"));
    versions.set("/Themes/bad\tname.zip", 5);
    CHECK_EQ(versions.text(), std::string("1764512345678\t/Themes/A2.zip\n"));

    test::MemoryFs sd;
    CHECK(versions.save(sd, "/3ds/themezer-3ds/item-versions.txt").has_value());
    auto loaded = updates::Versions::load(sd, "/3ds/themezer-3ds/item-versions.txt");
    CHECK_EQ(loaded.text(), versions.text());
    // nothing changed: not written again
    sd.data("/3ds/themezer-3ds/item-versions.txt") = {};
    CHECK(loaded.save(sd, "/3ds/themezer-3ds/item-versions.txt").has_value());
    CHECK(sd.data("/3ds/themezer-3ds/item-versions.txt").empty());
    CHECK(!updates::Versions::load(sd, "/missing.txt").get("/Themes/A2.zip"));
}

TEST(item_updates_queries_and_request)
{
    std::vector<updates::Download> downloads{{Kind::Themes, "A (Themezer-F8).zip", "F8", 1},
                                             {Kind::Themes, "A copy (Themezer-f8).zip", "F8", 1},
                                             {Kind::Themes, "B (Themezer-1A2D6).zip", "1A2D6", 1},
                                             {Kind::Badges, "C (Themezer-F8).zip", "F8", 1}};
    auto versions = updates::Versions::parse("100\t/Themes/A (Themezer-F8).zip\n200\t/Themes/A copy (Themezer-f8).zip\n");
    const auto queries = updates::queries(downloads, versions);
    REQUIRE(queries.size() == 3);
    CHECK(queries[0].kind == Kind::Themes && queries[0].id == "F8" && queries[0].version.value_or(0) == 200);
    CHECK(queries[1].id == "1A2D6" && !queries[1].version);
    CHECK(queries[2].kind == Kind::Badges && queries[2].id == "F8" && !queries[2].version);
    // a version Themezer can't read is never sent: the item would be dropped, rename and all
    const updates::Query unsafe{Kind::Themes, "1", int64_t(9007199254740992)};
    CHECK_EQ(updates::requestBody(std::span(&unsafe, 1)), std::string(R"({"items":[{"kind":"themes","id":"1"}]})"));
    CHECK_EQ(updates::requestBody(queries),
             std::string(R"({"items":[{"kind":"themes","id":"F8","version":200},{"kind":"themes","id":"1A2D6"},)"
                         R"({"kind":"badges","id":"F8"}]})"));
}

// The contract's shape (moonfish 489cb50bc, apps/api/docs/catalog-lookup.md), with the live Galaxy Alpha item.
TEST(item_updates_parse_answers)
{
    const std::string json = R"({"items":[
      {"asked":"F8","kind":"themes","newer":true,"updatedAt":1764512345678,"item":{"id":"1A2D6","hexId":"1A2D6",
        "legacyHexId":"F8","name":"Galaxy Alpha v1","author":"Jaludex","description":"x",
        "iconUrl":"https://3ds.themezer.net/app/v1/themes/1A2D6/icon.png",
        "downloadUrl":"https://3ds.themezer.net/app/v1/themes/1A2D6/download?src=update",
        "filename":"Galaxy Alpha v1 Theme by Jaludex (Themezer-T1A2D6).zip",
        "canonicalFilename":"Galaxy Alpha v1 Theme by Jaludex (Themezer-1A2D6).zip"}},
      {"asked":"25401","kind":"themes","newer":false,"updatedAt":1764000000000,"item":{"id":"25401","hexId":"25401",
        "legacyHexId":null,"name":"key lento","author":"jabula07",
        "downloadUrl":"https://3ds.themezer.net/app/v1/themes/25401/download?src=update",
        "filename":"key lento Theme by jabula07 (Themezer-T25401).zip",
        "canonicalFilename":"key lento Theme by jabula07 (Themezer-25401).zip"}},
      {"asked":"S1","kind":"wallpapers","newer":false,"updatedAt":1,"item":{"id":"1"}},
      {"asked":"S2","kind":"splashes","newer":false,"updatedAt":1},
      {"asked":"S3","kind":"splashes","newer":false,"updatedAt":1,"item":{"id":"T3","downloadUrl":"u","filename":"f"}},
      {"asked":"S4","kind":"splashes","newer":false,"updatedAt":1,"item":{"id":"4","canonicalFilename":"f.zip"}}
    ]})";
    const auto answers = updates::parseAnswers(json);
    REQUIRE(answers.has_value());
    REQUIRE(answers->size() == 2);
    const auto& galaxy = (*answers)[0];
    CHECK(galaxy.kind == Kind::Themes);
    CHECK_EQ(galaxy.asked, "F8");
    CHECK(galaxy.newer);
    CHECK_EQ(galaxy.updatedAt, int64_t(1764512345678));
    CHECK_EQ(galaxy.id, "1A2D6");
    CHECK_EQ(galaxy.legacyId, "F8");
    CHECK_EQ(galaxy.name, "Galaxy Alpha v1");
    CHECK_EQ(galaxy.author, "Jaludex");
    CHECK(galaxy.downloadUrl.ends_with("?src=update"));
    CHECK_EQ(galaxy.filename, kGalaxy);
    const auto& lento = (*answers)[1];
    CHECK(!lento.newer);
    CHECK_EQ(lento.asked, lento.id);
    CHECK(lento.legacyId.empty());
    CHECK_EQ(lento.filename, "key lento Theme by jabula07 (Themezer-25401).zip");

    CHECK(!updates::parseAnswers("not json"));
    CHECK(!updates::parseAnswers(R"({"message":"Too Many Requests"})"));
    CHECK(updates::parseAnswers(R"({"items":[]})")->empty());
}

TEST(item_updates_answers_by_kind_and_asked_id)
{
    const std::vector<updates::Answer> answers{answer(Kind::Themes, "F8", "1A2D6", kGalaxy),
                                               answer(Kind::Splashes, "F8", "1B92B", "Splash (Themezer-1B92B).zip")};
    const updates::Download theme{Kind::Themes, "A (Themezer-f8).zip", "f8", 1};
    const updates::Download splash{Kind::Splashes, "A (Themezer-F8).zip", "F8", 1};
    const updates::Download badge{Kind::Badges, "A (Themezer-F8).zip", "F8", 1};
    const updates::Download prefixed{Kind::Themes, "A (Themezer-TF8).zip", "TF8", 1};
    CHECK_EQ(updates::answerFor(answers, theme)->id, "1A2D6");
    CHECK_EQ(updates::answerFor(answers, splash)->id, "1B92B");
    CHECK(!updates::answerFor(answers, badge));
    CHECK(!updates::answerFor(answers, prefixed)); // asked as F8, not as TF8
}

TEST(item_updates_baseline)
{
    std::vector<updates::Download> downloads{{Kind::Themes, "A (Themezer-25401).zip", "25401", 1},
                                             {Kind::Themes, "B (Themezer-F8).zip", "F8", 1},
                                             {Kind::Themes, "C (Themezer-7).zip", "7", 1},
                                             {Kind::Themes, "D (Themezer-9).zip", "9", 1}};
    const std::vector<updates::Answer> answers{answer(Kind::Themes, "25401", "25401", "A.zip", false, 1000),
                                               answer(Kind::Themes, "F8", "1A2D6", kGalaxy, true, 2000),
                                               answer(Kind::Themes, "7", "7", "C.zip", false, 3000)};
    auto versions = updates::Versions::parse("5\t/Themes/C (Themezer-7).zip\n");
    updates::baseline(versions, downloads, answers);
    CHECK_EQ(versions.get("/Themes/A (Themezer-25401).zip").value_or(0), int64_t(1000));
    CHECK(!versions.get("/Themes/B (Themezer-F8).zip")); // newer: set when the update is in
    CHECK_EQ(versions.get("/Themes/C (Themezer-7).zip").value_or(0), int64_t(5));
    CHECK(!versions.get("/Themes/D (Themezer-9).zip")); // not answered
}

// The live case: "Galaxy Alpha v1", id 1A2D6, legacyHexId F8, under each old name a card can have.
TEST(item_updates_rename_old_ids_to_canonical)
{
    for (const std::string oldName : {"Galaxy Alpha v1 by Jaludex (Themezer-F8).zip",
                                      "Galaxy Alpha v1 Theme by Jaludex (Themezer-TF8).zip",
                                      "Galaxy Alpha v1 Theme by Jaludex (Themezer-T1A2D6).zip"})
    {
        test::MemoryFs sd;
        const Bytes archive = themeZip();
        sd.put("/Themes/" + oldName, archive);
        auto downloads = updates::findDownloads(sd, Kind::Themes);
        REQUIRE(downloads.size() == 1);
        const std::vector<updates::Answer> answers{
            answer(Kind::Themes, downloads[0].id, "1A2D6", kGalaxy, false, 1764512345678, "F8")};
        auto versions = updates::Versions::parse("9\t/Themes/" + oldName + "\n");
        CHECK_EQ(updates::rename(sd, Kind::Themes, downloads, answers, versions, {}), 1u);
        CHECK(!sd.hasFile("/Themes/" + oldName));
        REQUIRE(sd.hasFile("/Themes/" + kGalaxy));
        CHECK_EQ(sd.data("/Themes/" + kGalaxy), archive);
        CHECK_EQ(downloads[0].fileName, kGalaxy);
        CHECK_EQ(versions.get("/Themes/" + kGalaxy).value_or(0), int64_t(9));
        // asked again under its new name, it is the item's own ID: nothing more to do
        auto again = updates::findDownloads(sd, Kind::Themes);
        CHECK_EQ(updates::rename(sd, Kind::Themes, again, {{answer(Kind::Themes, "1A2D6", "1A2D6", kGalaxy)}},
                                 versions, {}),
                 0u);
    }
}

TEST(item_updates_rename_splashes_and_badge_sets)
{
    test::MemoryFs sd;
    sd.put("/Splashes/Blue by Ana (Themezer-26C).zip", test::storedZip({{"splashbottom.bin", {0x11}}}));
    sd.put("/Badges/Cats by Ana (Themezer-6D).zip", test::storedZip({{"badge.png", {0x22}}}));
    sd.put("/Badges/Metadata only (Themezer-BS33).zip",
           test::storedZip({{"__MACOSX/badge.png", {0x33}}, {"preview.png", {0x44}}}));
    auto all = allDownloads(sd);
    const std::vector<updates::Answer> answers{
        answer(Kind::Splashes, "26C", "1B92B", "Blue Splash by Ana (Themezer-1B92B).zip"),
        answer(Kind::Badges, "6D", "1B98F", "Cats Badge Set by Ana (Themezer-1B98F).zip"),
        answer(Kind::Badges, "BS33", "2D33", "Metadata only Badge Set by x (Themezer-2D33).zip")};
    updates::Versions versions;
    CHECK_EQ(updates::rename(sd, Kind::Splashes, all, answers, versions, {}), 1u);
    CHECK_EQ(updates::rename(sd, Kind::Badges, all, answers, versions, {}), 1u);
    CHECK(sd.hasFile("/Splashes/Blue Splash by Ana (Themezer-1B92B).zip"));
    CHECK(sd.hasFile("/Badges/Cats Badge Set by Ana (Themezer-1B98F).zip"));
    CHECK(sd.hasFile("/Badges/Metadata only (Themezer-BS33).zip")); // no badges in it
}

TEST(item_updates_rename_leaves_what_it_cant_prove)
{
    test::MemoryFs sd;
    const Bytes archive = themeZip();
    sd.put("/Themes/Unanswered (Themezer-T1).zip", archive);
    sd.put("/Themes/Broken (Themezer-T2).zip", {0x42});
    sd.put("/Themes/Wrong content (Themezer-T3).zip", test::storedZip({{"splash.bin", {0x42}}}));
    auto downloads = updates::findDownloads(sd, Kind::Themes);
    REQUIRE(downloads.size() == 3);
    const std::vector<updates::Answer> answers{answer(Kind::Themes, "T2", "AA2", "Broken (Themezer-AA2).zip"),
                                               answer(Kind::Themes, "T3", "AA3", "Wrong (Themezer-AA3).zip")};
    updates::Versions versions;
    CHECK_EQ(updates::rename(sd, Kind::Themes, downloads, answers, versions, {}), 0u);
    CHECK(sd.hasFile("/Themes/Unanswered (Themezer-T1).zip"));
    CHECK(sd.hasFile("/Themes/Broken (Themezer-T2).zip"));
    CHECK(sd.hasFile("/Themes/Wrong content (Themezer-T3).zip"));
}

TEST(item_updates_rename_never_takes_a_name_or_splits_a_set)
{
    test::MemoryFs sd;
    const Bytes archive = themeZip();
    sd.put("/Themes/One (Themezer-T1).zip", archive);
    sd.put("/Themes/one (Themezer-A01).ZIP", {0x55}); // the name it would get, in another case
    sd.put("/Themes/Two (Themezer-T2).zip", archive);
    sd.put("/Themes/Two (Themezer-A02).zip/Keep", {0x56}); // a folder of that name
    sd.put("/Themes/Three (Themezer-T3).zip", archive);
    sd.put("/Themes/Four (Themezer-T4).zip", archive); // another item, the same name wanted
    sd.put("/Badges/Odd (Themezer-BS9).zip", test::storedZip({{"badge.png", {0x22}}}));
    sd.put("/Badges/Odd (Themezer-BS9)/extra.png", {0x33}); // one set with the zip
    auto downloads = allDownloads(sd);
    const std::vector<updates::Answer> answers{
        answer(Kind::Themes, "T1", "A01", "One (Themezer-A01).zip"),
        answer(Kind::Themes, "T2", "A02", "Two (Themezer-A02).zip"),
        answer(Kind::Themes, "T3", "A03", "Same (Themezer-A03).zip"),
        answer(Kind::Themes, "T4", "A04", "Same (Themezer-A03).zip"),
        answer(Kind::Badges, "BS9", "B09", "Odd Badge Set by x (Themezer-B09).zip")};
    updates::Versions versions;
    CHECK_EQ(updates::rename(sd, Kind::Themes, downloads, answers, versions, {}), 0u);
    CHECK_EQ(updates::rename(sd, Kind::Badges, downloads, answers, versions, {}), 0u);
    for (const auto& download : downloads)
        CHECK(sd.hasFile(std::string(updates::folderOf(download.kind)) + "/" + download.fileName));
    CHECK_EQ(sd.data("/Themes/one (Themezer-A01).ZIP"), Bytes{0x55});
    CHECK_EQ(sd.data("/Themes/Two (Themezer-A02).zip/Keep"), Bytes{0x56});
}

TEST(item_updates_rename_rechecks_and_can_be_cancelled)
{
    test::MemoryFs sd;
    const std::string fileName = "/Themes/Forest (Themezer-T2).zip";
    sd.put(fileName, themeZip());
    auto downloads = updates::findDownloads(sd, Kind::Themes);
    const std::vector<updates::Answer> answers{answer(Kind::Themes, "T2", "1F02", "Forest (Themezer-1F02).zip")};
    updates::Versions versions;
    sd.put(fileName, test::storedZip({{"body_LZ.bin", test::themeBody(0, 0x3000)}})); // changed since the scan
    CHECK_EQ(updates::rename(sd, Kind::Themes, downloads, answers, versions, {}), 0u);

    downloads = updates::findDownloads(sd, Kind::Themes);
    CancelToken cancelled;
    cancelled.cancel();
    CHECK_EQ(updates::rename(sd, Kind::Themes, downloads, answers, versions, cancelled), 0u);
    CHECK(sd.hasFile(fileName));
    CHECK_EQ(updates::rename(sd, Kind::Themes, downloads, answers, versions, {}), 1u);
    CHECK(sd.hasFile("/Themes/Forest (Themezer-1F02).zip"));
}

// The owner's card: the 2026-06 download under its legacy ID, and the copy a QR scan saved beside it.
TEST(item_updates_rename_keeps_both_copies_of_an_item)
{
    test::MemoryFs sd;
    sd.put("/Themes/Galaxy Alpha v1 by Jaludex (Themezer-F8).zip", themeZip());
    sd.put("/Themes/" + kGalaxy, themeZip());
    auto downloads = updates::findDownloads(sd, Kind::Themes);
    // the copy under the current ID has a version and is up to date: Themezer doesn't answer for it
    const std::vector<updates::Answer> answers{answer(Kind::Themes, "F8", "1A2D6", kGalaxy, false, 1, "F8")};
    updates::Versions versions;
    CHECK_EQ(updates::rename(sd, Kind::Themes, downloads, answers, versions, {}), 0u);
    CHECK(sd.hasFile("/Themes/Galaxy Alpha v1 by Jaludex (Themezer-F8).zip"));
    CHECK(sd.hasFile("/Themes/" + kGalaxy));
}

// An update of it: the new file under the canonical name (in place of the copy there), then the other copy deleted.
TEST(item_updates_install_deletes_only_proven_copies)
{
    test::MemoryFs sd;
    const std::string legacy = "/Themes/Galaxy Alpha v1 by Jaludex (Themezer-F8).zip";
    sd.put(legacy, themeZip(1));
    sd.put("/Themes/" + kGalaxy, themeZip(2));
    sd.put("/Themes/Galaxy Alpha v1 by Jaludex (248).zip", themeZip(3));       // ThemePlaza's number for F8
    sd.put("/Themes/Galaxy Alpha v1 (Themezer-TF8) copy.zip", themeZip(4));   // asked, but not answered
    sd.put("/Themes/Galaxy Alpha v1 (Themezer-T1A2D7).zip", themeZip(5));     // another item
    sd.put("/Themes/Galaxy splash (Themezer-SF8).zip", themeZip(6));          // another kind's prefix
    auto downloads = updates::findDownloads(sd, Kind::Themes);
    // the copy under the current ID isn't answered (up to date by its own version): its name proves it
    const std::vector<updates::Answer> answers{
        answer(Kind::Themes, "F8", "1A2D6", kGalaxy, true, 1764600000000, "F8"),
        answer(Kind::Themes, "T1A2D7", "1A2D7", "Other (Themezer-1A2D7).zip")};
    auto versions = updates::Versions::parse("5\t" + legacy + "\n");
    const Bytes update = themeZip(9);
    auto updated = updates::install(sd, answers[0], downloads, answers, update, versions);
    REQUIRE(updated.has_value());
    CHECK_EQ(updated->path, "/Themes/" + kGalaxy);
    CHECK_EQ(sd.data("/Themes/" + kGalaxy), update);
    CHECK(updated->deleted == std::vector<std::string>{legacy});
    CHECK(!sd.hasFile(legacy));
    CHECK(!sd.hasFile("/Themes/" + kGalaxy + ".old"));
    CHECK(!sd.hasFile("/Themes/" + kGalaxy + ".part"));
    for (const char* kept : {"/Themes/Galaxy Alpha v1 by Jaludex (248).zip", "/Themes/Galaxy Alpha v1 (Themezer-TF8) copy.zip",
                             "/Themes/Galaxy Alpha v1 (Themezer-T1A2D7).zip", "/Themes/Galaxy splash (Themezer-SF8).zip"})
        CHECK(sd.hasFile(kept));
    CHECK_EQ(versions.get("/Themes/" + kGalaxy).value_or(0), int64_t(1764600000000));
    CHECK(!versions.get(legacy));
}

TEST(item_updates_install_keeps_copies_it_cant_prove)
{
    test::MemoryFs sd;
    const std::string legacy = "/Themes/Galaxy Alpha v1 by Jaludex (Themezer-F8).zip";
    sd.put(legacy, themeZip(1));
    auto downloads = updates::findDownloads(sd, Kind::Themes);
    const std::vector<updates::Answer> answers{answer(Kind::Themes, "F8", "1A2D6", kGalaxy, true, 7, "F8")};
    updates::Versions versions;

    // changed since the check: kept
    sd.put(legacy, test::storedZip({{"body_LZ.bin", test::themeBody(0, 0x3000)}}));
    auto updated = updates::install(sd, answers[0], downloads, answers, themeZip(9), versions);
    REQUIRE(updated.has_value());
    CHECK(updated->deleted.empty());
    CHECK(sd.hasFile(legacy));
    CHECK(sd.hasFile("/Themes/" + kGalaxy));
}

TEST(item_updates_install_refuses_without_changing_anything)
{
    test::MemoryFs sd;
    const std::string legacy = "/Themes/Galaxy Alpha v1 by Jaludex (Themezer-F8).zip";
    sd.put(legacy, themeZip(1));
    sd.put("/Themes/" + kGalaxy, {0x77}); // the item's name, but not a theme
    auto downloads = updates::findDownloads(sd, Kind::Themes);
    const std::vector<updates::Answer> answers{answer(Kind::Themes, "F8", "1A2D6", kGalaxy, true, 7, "F8")};
    updates::Versions versions;

    // a splash where a theme should be
    auto wrong = updates::install(sd, answers[0], downloads, answers, test::storedZip({{"splash.bin", {1}}}), versions);
    CHECK(!wrong.has_value());
    // another file has the name: not overwritten
    auto taken = updates::install(sd, answers[0], downloads, answers, themeZip(9), versions);
    CHECK(!taken.has_value());
    CHECK_EQ(sd.data("/Themes/" + kGalaxy), Bytes{0x77});
    CHECK(sd.hasFile(legacy));
    CHECK(!sd.hasFile("/Themes/" + kGalaxy + ".part"));
    CHECK(!versions.get("/Themes/" + kGalaxy));
}

// The API's own contract snapshot (moonfish 6a1db8bb4, rest.db-spec.ts.snap "Themezer-3DS app/v1 updates"), less the
// image URLs and descriptions: a newer item asked by a legacy ID, a splash asked in lower case, an unversioned badge set.
TEST(item_updates_parse_contract_snapshot)
{
    const auto answers = updates::parseAnswers(
        R"({"items":[{"asked":"ABD7","item":{"author":"seed-owner","canonicalFilename":"Pastel Home Theme by seed-owner (Themezer-1).zip","downloadUrl":"https://3ds.themezer.net/app/v1/themes/1/download?src=update","filename":"Pastel Home Theme by seed-owner (Themezer-T1).zip","hexId":"1","id":"1","name":"Pastel Home"},"kind":"themes","newer":true,"updatedAt":1767960000000},)"
        R"({"asked":"sABDB","item":{"author":"seed-other","canonicalFilename":"Top Screen Splash Splash by seed-other (Themezer-1).zip","downloadUrl":"https://3ds.themezer.net/app/v1/splashes/1/download?src=update","filename":"Top Screen Splash Splash by seed-other (Themezer-S1).zip","hexId":"1","id":"1","name":"Top Screen Splash"},"kind":"splashes","newer":false,"updatedAt":1768046400000},)"
        R"({"asked":"1","item":{"author":"seed-owner","badgeCount":2,"canonicalFilename":"Mario Badges Badge Set by seed-owner (Themezer-1).zip","downloadUrl":"https://3ds.themezer.net/app/v1/badges/1/download?src=update","filename":"Mario Badges Badge Set by seed-owner (Themezer-BS1).zip","hexId":"1","id":"1","name":"Mario Badges"},"kind":"badges","newer":false,"updatedAt":1768132800000}]})");
    REQUIRE(answers.has_value());
    REQUIRE(answers->size() == 3);
    CHECK((*answers)[0].newer && (*answers)[0].id == "1" && (*answers)[0].asked == "ABD7");
    CHECK_EQ((*answers)[0].filename, "Pastel Home Theme by seed-owner (Themezer-1).zip");
    CHECK((*answers)[0].legacyId.empty());
    CHECK((*answers)[1].kind == Kind::Splashes);
    // the file "(Themezer-SABDB)" is asked as SABDB; the answer's "sABDB" is it
    const updates::Download splash{Kind::Splashes, "Top (Themezer-SABDB).zip", "SABDB", 1};
    CHECK(updates::answerFor(*answers, splash) == &(*answers)[1]);
    CHECK((*answers)[2].kind == Kind::Badges && (*answers)[2].updatedAt == 1768132800000);
}

// The likeliest failure: the SD card is full. Nothing is deleted, nothing replaced, nothing half written.
TEST(item_updates_install_on_a_full_card_changes_nothing)
{
    test::MemoryFs sd;
    const std::string legacy = "/Themes/Galaxy Alpha v1 by Jaludex (Themezer-F8).zip";
    const Bytes old = themeZip(1);
    const Bytes canonical = themeZip(2);
    sd.put(legacy, old);
    sd.put("/Themes/" + kGalaxy, canonical);
    auto downloads = updates::findDownloads(sd, Kind::Themes);
    const std::vector<updates::Answer> answers{answer(Kind::Themes, "F8", "1A2D6", kGalaxy, true, 7, "F8")};
    auto versions = updates::Versions::parse("5\t/Themes/" + kGalaxy + "\n");
    sd.failWritesAfter(0);
    CHECK(!updates::install(sd, answers[0], downloads, answers, themeZip(9), versions).has_value());
    CHECK_EQ(sd.data(legacy), old);
    CHECK_EQ(sd.data("/Themes/" + kGalaxy), canonical);
    CHECK(!sd.hasFile("/Themes/" + kGalaxy + ".part"));
    CHECK(!sd.hasFile("/Themes/" + kGalaxy + ".old"));
    CHECK_EQ(versions.get("/Themes/" + kGalaxy).value_or(0), int64_t(5));
}

// Only a missing store is empty. One that can't be read (here: too big) is never written over that run.
TEST(item_updates_versions_unreadable_store_is_kept)
{
    test::MemoryFs sd;
    const std::string store = "/3ds/themezer-3ds/item-versions.txt";
    auto missing = updates::Versions::load(sd, store);
    missing.set("/Themes/A.zip", 5);
    CHECK(missing.save(sd, store).has_value());
    CHECK(sd.hasFile(store));

    const Bytes big(4 * 1024 * 1024 + 1, 'x');
    sd.put(store, big);
    auto unreadable = updates::Versions::load(sd, store);
    CHECK(unreadable.save(sd, store).has_value() == false); // fails with the read error, even with nothing changed
    unreadable.set("/Themes/A.zip", 6);
    CHECK(!unreadable.save(sd, store).has_value());
    CHECK_EQ(sd.data(store), big);
}

TEST(item_updates_versions_prune_gone_files)
{
    test::MemoryFs sd;
    sd.put("/Themes/Here (Themezer-1A2D6).zip", themeZip());
    auto versions = updates::Versions::parse("5\t/Themes/Here (Themezer-1A2D6).zip\n6\t/Themes/Gone (Themezer-F8).zip\n");
    versions.prune(sd);
    CHECK_EQ(versions.text(), std::string("5\t/Themes/Here (Themezer-1A2D6).zip\n"));
    CHECK(versions.save(sd, "/v.txt").has_value());
    CHECK(sd.hasFile("/v.txt"));
}

// Reviewi's probe: a badge-set zip that is a proven copy, with a folder of its stem beside it. The two make one set,
// so the update keeps the zip.
TEST(item_updates_install_keeps_a_copy_paired_with_a_folder)
{
    test::MemoryFs sd;
    const Bytes set = test::storedZip({{"badge.png", {0x22}}});
    const std::string paired = "/Badges/Cats (Themezer-BS22) extra.zip";
    sd.put(paired, set);
    sd.put("/Badges/Cats (Themezer-BS22) extra/more.png", {0x33});
    sd.put("/Badges/Cats (Themezer-BS22).zip", set);
    auto downloads = updates::findDownloads(sd, Kind::Badges);
    REQUIRE(downloads.size() == 2);
    const std::string name = "Cats Badge Set by Ana (Themezer-2D22).zip";
    const std::vector<updates::Answer> answers{answer(Kind::Badges, "BS22", "2D22", name, true, 7, "22")};
    updates::Versions versions;
    auto updated = updates::install(sd, answers[0], downloads, answers, set, versions);
    REQUIRE(updated.has_value());
    CHECK(updated->deleted == std::vector<std::string>{"/Badges/Cats (Themezer-BS22).zip"});
    CHECK(updated->kept == std::vector<std::string>{paired});
    CHECK(sd.hasFile(paired));
    CHECK(sd.hasFile("/Badges/" + name));
}
