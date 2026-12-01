// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#include "core/zip.hpp"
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

TEST(item_updates_queries_and_request)
{
    std::vector<updates::Download> downloads{{Kind::Themes, "A (Themezer-F8).zip", "F8", 1},
                                             {Kind::Themes, "A copy (Themezer-f8).zip", "F8", 1},
                                             {Kind::Themes, "B (Themezer-1A2D6).zip", "1A2D6", 1},
                                             {Kind::Badges, "C (Themezer-F8).zip", "F8", 1}};
    downloads[0].version = 100;
    downloads[1].version = 200;
    const auto queries = updates::queries(downloads);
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
        CHECK_EQ(updates::rename(sd, Kind::Themes, downloads, answers, {}), 1u);
        CHECK(!sd.hasFile("/Themes/" + oldName));
        REQUIRE(sd.hasFile("/Themes/" + kGalaxy));
        CHECK_EQ(sd.data("/Themes/" + kGalaxy), archive);
        CHECK_EQ(downloads[0].fileName, kGalaxy);
        // asked again under its new name, it is the item's own ID: nothing more to do
        auto again = updates::findDownloads(sd, Kind::Themes);
        CHECK_EQ(updates::rename(sd, Kind::Themes, again, {{answer(Kind::Themes, "1A2D6", "1A2D6", kGalaxy)}},
                                 {}),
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
    CHECK_EQ(updates::rename(sd, Kind::Splashes, all, answers, {}), 1u);
    CHECK_EQ(updates::rename(sd, Kind::Badges, all, answers, {}), 1u);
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
    CHECK_EQ(updates::rename(sd, Kind::Themes, downloads, answers, {}), 0u);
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
    CHECK_EQ(updates::rename(sd, Kind::Themes, downloads, answers, {}), 0u);
    CHECK_EQ(updates::rename(sd, Kind::Badges, downloads, answers, {}), 0u);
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
    sd.put(fileName, test::storedZip({{"body_LZ.bin", test::themeBody(0, 0x3000)}})); // changed since the scan
    CHECK_EQ(updates::rename(sd, Kind::Themes, downloads, answers, {}), 0u);

    downloads = updates::findDownloads(sd, Kind::Themes);
    CancelToken cancelled;
    cancelled.cancel();
    CHECK_EQ(updates::rename(sd, Kind::Themes, downloads, answers, cancelled), 0u);
    CHECK(sd.hasFile(fileName));
    CHECK_EQ(updates::rename(sd, Kind::Themes, downloads, answers, {}), 1u);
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
    CHECK_EQ(updates::rename(sd, Kind::Themes, downloads, answers, {}), 0u);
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
    const Bytes update = themeZip(9);
    auto updated = updates::install(sd, answers[0], downloads, answers, update);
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
}

TEST(item_updates_install_keeps_copies_it_cant_prove)
{
    test::MemoryFs sd;
    const std::string legacy = "/Themes/Galaxy Alpha v1 by Jaludex (Themezer-F8).zip";
    sd.put(legacy, themeZip(1));
    auto downloads = updates::findDownloads(sd, Kind::Themes);
    const std::vector<updates::Answer> answers{answer(Kind::Themes, "F8", "1A2D6", kGalaxy, true, 7, "F8")};

    // changed since the check: kept
    sd.put(legacy, test::storedZip({{"body_LZ.bin", test::themeBody(0, 0x3000)}}));
    auto updated = updates::install(sd, answers[0], downloads, answers, themeZip(9));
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

    // a splash where a theme should be
    auto wrong = updates::install(sd, answers[0], downloads, answers, test::storedZip({{"splash.bin", {1}}}));
    CHECK(!wrong.has_value());
    // another file has the name: not overwritten
    auto taken = updates::install(sd, answers[0], downloads, answers, themeZip(9));
    CHECK(!taken.has_value());
    CHECK_EQ(sd.data("/Themes/" + kGalaxy), Bytes{0x77});
    CHECK(sd.hasFile(legacy));
    CHECK(!sd.hasFile("/Themes/" + kGalaxy + ".part"));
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
    sd.failWritesAfter(0);
    CHECK(!updates::install(sd, answers[0], downloads, answers, themeZip(9)).has_value());
    CHECK_EQ(sd.data(legacy), old);
    CHECK_EQ(sd.data("/Themes/" + kGalaxy), canonical);
    CHECK(!sd.hasFile("/Themes/" + kGalaxy + ".part"));
    CHECK(!sd.hasFile("/Themes/" + kGalaxy + ".old"));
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
    auto updated = updates::install(sd, answers[0], downloads, answers, set);
    REQUIRE(updated.has_value());
    CHECK(updated->deleted == std::vector<std::string>{"/Badges/Cats (Themezer-BS22).zip"});
    CHECK(updated->kept == std::vector<std::string>{paired});
    CHECK(sd.hasFile(paired));
    CHECK(sd.hasFile("/Badges/" + name));
}

namespace
{

// the end of cdn.themezer.net/3ds/themes/<uuid>/theme.zip of 25401 (1126485 bytes), read on 2026-12-01
constexpr uint8_t kEnd25401[] = {
    0x50, 0x4b, 0x01, 0x02, 0x14, 0x00, 0x14, 0x00, 0x00, 0x00, 0x08, 0x00, 0x6a, 0x58, 0x81, 0x5d, 0x6c, 0xeb, 0xa6, 0x0a,
    0xfd, 0xa0, 0x01, 0x00, 0xf1, 0xcf, 0x01, 0x00, 0x0b, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x62, 0x6f, 0x64, 0x79, 0x5f, 0x4c, 0x5a, 0x2e, 0x62, 0x69, 0x6e, 0x50, 0x4b, 0x01,
    0x02, 0x14, 0x00, 0x14, 0x00, 0x00, 0x00, 0x08, 0x00, 0x6a, 0x58, 0x81, 0x5d, 0xe1, 0xa7, 0x96, 0xf2, 0xc2, 0x93, 0x0d,
    0x00, 0xe0, 0x43, 0x12, 0x00, 0x09, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x26,
    0xa1, 0x01, 0x00, 0x62, 0x67, 0x6d, 0x2e, 0x62, 0x63, 0x73, 0x74, 0x6d, 0x50, 0x4b, 0x01, 0x02, 0x14, 0x00, 0x14, 0x00,
    0x00, 0x00, 0x08, 0x00, 0x6a, 0x58, 0x81, 0x5d, 0x71, 0x1d, 0x1d, 0x87, 0xa5, 0xcb, 0x01, 0x00, 0x99, 0xcc, 0x01, 0x00,
    0x0b, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0f, 0x35, 0x0f, 0x00, 0x70, 0x72,
    0x65, 0x76, 0x69, 0x65, 0x77, 0x2e, 0x70, 0x6e, 0x67, 0x50, 0x4b, 0x01, 0x02, 0x14, 0x00, 0x14, 0x00, 0x00, 0x00, 0x08,
    0x00, 0x6a, 0x58, 0x81, 0x5d, 0x91, 0x78, 0x51, 0x1d, 0x8e, 0x1c, 0x00, 0x00, 0x89, 0x1c, 0x00, 0x00, 0x08, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xdd, 0x00, 0x11, 0x00, 0x69, 0x63, 0x6f, 0x6e, 0x2e,
    0x70, 0x6e, 0x67, 0x50, 0x4b, 0x01, 0x02, 0x14, 0x00, 0x14, 0x00, 0x00, 0x00, 0x08, 0x00, 0x6a, 0x58, 0x81, 0x5d, 0x14,
    0x82, 0x6c, 0x7d, 0x71, 0x11, 0x00, 0x00, 0xc0, 0x36, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x91, 0x1d, 0x11, 0x00, 0x69, 0x6e, 0x66, 0x6f, 0x2e, 0x73, 0x6d, 0x64, 0x68, 0x50, 0x4b,
    0x05, 0x06, 0x00, 0x00, 0x00, 0x00, 0x05, 0x00, 0x05, 0x00, 0x16, 0x01, 0x00, 0x00, 0x29, 0x2f, 0x11, 0x00, 0x00, 0x00,
};
constexpr uint64_t kSize25401 = 1126485;
// the end of cdn.themezer.net/3ds/themes/<uuid>/theme.zip of 1A2D6 (3433060 bytes), read on 2026-12-01
constexpr uint8_t kEnd1A2D6[] = {
    0x50, 0x4b, 0x01, 0x02, 0x14, 0x00, 0x14, 0x00, 0x00, 0x00, 0x08, 0x00, 0x60, 0x0a, 0x46, 0x5d, 0x32, 0xe4, 0x93, 0x88,
    0x57, 0xd1, 0x03, 0x00, 0xe5, 0x3f, 0x04, 0x00, 0x0b, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x62, 0x6f, 0x64, 0x79, 0x5f, 0x4c, 0x5a, 0x2e, 0x62, 0x69, 0x6e, 0x50, 0x4b, 0x01,
    0x02, 0x14, 0x00, 0x14, 0x00, 0x00, 0x00, 0x08, 0x00, 0x60, 0x0a, 0x46, 0x5d, 0x8b, 0x7c, 0x1b, 0x31, 0x74, 0xca, 0x2d,
    0x00, 0x20, 0xdd, 0x30, 0x00, 0x09, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80,
    0xd1, 0x03, 0x00, 0x62, 0x67, 0x6d, 0x2e, 0x62, 0x63, 0x73, 0x74, 0x6d, 0x50, 0x4b, 0x01, 0x02, 0x14, 0x00, 0x14, 0x00,
    0x00, 0x00, 0x08, 0x00, 0x60, 0x0a, 0x46, 0x5d, 0xce, 0x44, 0x57, 0xbb, 0x55, 0x9d, 0x02, 0x00, 0x1e, 0x9e, 0x02, 0x00,
    0x0b, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1b, 0x9c, 0x31, 0x00, 0x70, 0x72,
    0x65, 0x76, 0x69, 0x65, 0x77, 0x2e, 0x70, 0x6e, 0x67, 0x50, 0x4b, 0x01, 0x02, 0x14, 0x00, 0x14, 0x00, 0x00, 0x00, 0x08,
    0x00, 0x60, 0x0a, 0x46, 0x5d, 0x1c, 0xeb, 0xef, 0xf7, 0x2c, 0x19, 0x00, 0x00, 0x27, 0x19, 0x00, 0x00, 0x08, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x99, 0x39, 0x34, 0x00, 0x69, 0x63, 0x6f, 0x6e, 0x2e,
    0x70, 0x6e, 0x67, 0x50, 0x4b, 0x01, 0x02, 0x14, 0x00, 0x14, 0x00, 0x00, 0x00, 0x08, 0x00, 0x60, 0x0a, 0x46, 0x5d, 0x96,
    0x31, 0x24, 0x19, 0x26, 0x0e, 0x00, 0x00, 0xc0, 0x36, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0xeb, 0x52, 0x34, 0x00, 0x69, 0x6e, 0x66, 0x6f, 0x2e, 0x73, 0x6d, 0x64, 0x68, 0x50, 0x4b,
    0x05, 0x06, 0x00, 0x00, 0x00, 0x00, 0x05, 0x00, 0x05, 0x00, 0x16, 0x01, 0x00, 0x00, 0x38, 0x61, 0x34, 0x00, 0x00, 0x00,
};
constexpr uint64_t kSize1A2D6 = 3433060;

// A file of that size whose last bytes are those: the app reads only a zip's end to list it.
class EndOfFile final : public Reader
{
public:
    EndOfFile(std::span<const uint8_t> end, uint64_t size) : end_(end), size_(size) {}
    uint64_t size() const override { return size_; }
    Expected<void> readAt(uint64_t offset, MutableByteSpan out) override
    {
        if (offset + out.size() > size_)
            return fail(Errc::InvalidData, "past the end");
        const uint64_t endStart = size_ - end_.size();
        for (size_t i = 0; i < out.size(); ++i)
            out[i] = offset + i >= endStart ? end_[offset + i - endStart] : 0;
        return {};
    }

private:
    std::span<const uint8_t> end_;
    uint64_t size_;
};

uint16_t dosDate(int year, int month, int day)
{
    return static_cast<uint16_t>((year - 1980) << 9 | month << 5 | day);
}

uint16_t dosTime(int hour, int minute, int second)
{
    return static_cast<uint16_t>(hour << 11 | minute << 5 | second / 2);
}

} // namespace

TEST(item_updates_dos_time_is_utc)
{
    CHECK_EQ(dosTimeToUnixMs(dosDate(2026, 12, 1), dosTime(11, 3, 20)).value_or(0), int64_t(1796123000000));
    CHECK_EQ(dosTimeToUnixMs(dosDate(1980, 1, 1), dosTime(0, 0, 0)).value_or(0), int64_t(315532800000));
    CHECK_EQ(dosTimeToUnixMs(dosDate(2000, 2, 29), dosTime(23, 59, 58)).value_or(0), int64_t(951868798000));
    CHECK_EQ(dosTimeToUnixMs(dosDate(2107, 12, 31), dosTime(23, 59, 58)).value_or(0), int64_t(4354819198000));
    // seconds are stored halved: 21 s reads as 20 s
    CHECK_EQ(dosTimeToUnixMs(dosDate(2026, 12, 1), dosTime(11, 3, 21)).value_or(0), int64_t(1796123000000));
    // not a date or time: 0 (what tools write for none), month 13, day 0, Feb 29 of 2026, 24:00, minute 60, second 60
    for (const auto& [date, time] : std::initializer_list<std::pair<uint16_t, uint16_t>>{
             {0, 0}, {dosDate(2026, 13, 1), 0}, {dosDate(2026, 1, 0), 0}, {dosDate(2026, 2, 29), 0},
             {dosDate(2026, 1, 1), dosTime(24, 0, 0)}, {dosDate(2026, 1, 1), dosTime(0, 60, 0)},
             {dosDate(2026, 1, 1), uint16_t(30)}})
        CHECK(!dosTimeToUnixMs(date, time));
}

// Live archives (2026-12-01): Themezer stamped each entry with the build time, in UTC, after the item's updatedAt.
TEST(item_updates_version_from_a_themezer_zip)
{
    // 25401 "key lento": built 2026-12-01 11:03:20 (even seconds), updatedAt 1796122938095 (11:02:18.095)
    const auto lento = updates::archiveVersion(std::make_shared<EndOfFile>(kEnd25401, kSize25401));
    CHECK_EQ(lento.value_or(0), int64_t(1796123000000 + 2000));
    CHECK(*lento > 1796122938095);
    // 1A2D6 "Galaxy Alpha v1": rebuilt 2026-10-06 01:19:00 without an edit, updatedAt 1782875870773 (2026-07-01)
    const auto galaxy = updates::archiveVersion(std::make_shared<EndOfFile>(kEnd1A2D6, kSize1A2D6));
    CHECK_EQ(galaxy.value_or(0), int64_t(1791249540000 + 2000));
    CHECK(*galaxy > 1782875870773);
}

// The 2 s cover the rounding: a build in the same even second as the edit, or the one after, still reads as at or
// after it.
TEST(item_updates_version_covers_the_two_second_rounding)
{
    const int64_t edit = 1796123001999; // 11:03:21.999, the last moment that's stamped 11:03:20
    Bytes zip = test::storedZip({{"body_LZ.bin", test::themeBody(1)}});
    // storedZip writes no time; stamp its one central-directory entry 11:03:20
    const size_t central = std::string_view(reinterpret_cast<const char*>(zip.data()), zip.size()).rfind("PK\x01\x02");
    REQUIRE(central != std::string_view::npos);
    const uint16_t time = dosTime(11, 3, 21), date = dosDate(2026, 12, 1);
    zip[central + 12] = time & 0xFF;
    zip[central + 13] = time >> 8;
    zip[central + 14] = date & 0xFF;
    zip[central + 15] = date >> 8;
    const auto version = updates::archiveVersion(std::make_shared<MemoryReader>(zip));
    REQUIRE(version.has_value());
    CHECK(*version >= edit); // Themezer answers newer only when updatedAt > version
    CHECK_EQ(*version, int64_t(1796123002000));
}

TEST(item_updates_version_missing)
{
    // no time on any entry (storedZip writes 0): no version
    CHECK(!updates::archiveVersion(std::make_shared<MemoryReader>(test::storedZip({{"body_LZ.bin", {1}}}))));
    // not a zip
    CHECK(!updates::archiveVersion(std::make_shared<MemoryReader>(Bytes{0x42})));
    // findDownloads gives each file its version, or none
    test::MemoryFs sd;
    sd.put("/Themes/Untimed (Themezer-1A2D6).zip", test::storedZip({{"body_LZ.bin", test::themeBody(1)}}));
    const auto downloads = updates::findDownloads(sd, Kind::Themes);
    REQUIRE(downloads.size() == 1);
    CHECK(!downloads[0].version);
    CHECK_EQ(updates::requestBody(updates::queries(downloads)),
             std::string(R"({"items":[{"kind":"themes","id":"1A2D6"}]})"));
}
