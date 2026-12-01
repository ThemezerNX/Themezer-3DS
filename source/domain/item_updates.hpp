// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

// Themezer's item updates for the downloads on the SD card, through app/v1's update check:
//   POST <api>/updates {"items":[{"kind":"themes","id":"F8","version":1764500000000}]}, at most 100 items
//   {"items":[{"asked":"F8","kind":"themes","newer":true,"updatedAt":1764512345678,"item":{...as in a list}}]}
// Themezer answers for an asked item when it is newer, when the asked ID isn't the item's (a rename), or when no version
// was sent (a first version); an unanswered file has nothing to do, and is never taken for gone. An answer whose asked
// ID isn't the item's ID names a
// file with an old ID (prefixed, or pre-catalog "legacy"), which is renamed to the item's canonical name. A version is
// the item's updatedAt as an earlier answer gave it, kept per file in the app's folder; a file without one is never
// newer, and the answer gives it its first. No net or libctru here, so the host tests build it.

#pragma once

#include "core/cancel.hpp"
#include "core/io.hpp"

#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tz::updates
{

enum class Kind : uint8_t
{
    Themes,
    Splashes,
    Badges,
};
constexpr Kind kKinds[] = {Kind::Themes, Kind::Splashes, Kind::Badges};
const char* kindName(Kind kind); // as app/v1 says it: "themes"
const char* folderOf(Kind kind); // "/Themes"
const char* prefixOf(Kind kind); // the kind's letters in an old ID: "T"

// At most this many items in one check, as Themezer allows.
constexpr size_t kMaxItemsPerCheck = 100;

// A Themezer download on the SD card: a zip in its kind's folder whose name carries one Themezer ID, as written there
// ("1A2D6", "T1A2D6", "TF8", "F8").
struct Download
{
    Kind kind = Kind::Themes;
    std::string fileName;
    std::string id;
    uint64_t size = 0;
};
// The kind's downloads. A missing or unreadable folder has none.
std::vector<Download> findDownloads(FileSystem& sd, Kind kind);

// The version each file has, by its path: the updatedAt of the item as it was when it was downloaded or first checked.
// As text, a line for each: "<milliseconds>\t<path>".
class Versions
{
public:
    static Versions parse(std::string_view text);
    std::string text() const;
    // A missing file is an empty store. One that can't be read is never saved over: save() then fails with the error.
    static Versions load(FileSystem& sd, std::string_view path);
    // Only when something changed since it was loaded.
    Expected<void> save(FileSystem& sd, std::string_view path);
    // Forgets the files that aren't on the SD card any more (not those it can't tell of).
    void prune(FileSystem& sd);

    std::optional<int64_t> get(std::string_view path) const;
    void set(std::string_view path, int64_t version);
    void erase(std::string_view path);
    void move(std::string_view from, std::string_view to);

private:
    struct Less
    {
        using is_transparent = void;
        bool operator()(std::string_view a, std::string_view b) const;
    };
    std::map<std::string, int64_t, Less> versions_;
    bool changed_ = false;
    std::optional<Error> unreadable_; // why load() couldn't read it
};

struct Query
{
    Kind kind = Kind::Themes;
    std::string id;
    std::optional<int64_t> version;
};
// One query for each kind and ID, in the order found. An item on the SD card more than once is as new as its newest
// copy; a file without a version leaves it out.
std::vector<Query> queries(std::span<const Download> downloads, const Versions& versions);
// The body of a check of these (at most kMaxItemsPerCheck).
std::string requestBody(std::span<const Query> queries);

struct Answer
{
    Kind kind = Kind::Themes;
    std::string asked; // the ID as asked
    bool newer = false;
    int64_t updatedAt = 0;
    // the item
    std::string id;       // its canonical ID
    std::string legacyId; // its pre-catalog one, if it has one
    std::string name;
    std::string author;
    std::string downloadUrl; // marked as an update's, so that it isn't counted
    std::string filename;    // its canonical file name, made safe for the SD card
};
// Answers without what they need (a known kind, the asked ID, a canonical ID, a download, a version) are left out.
Expected<std::vector<Answer>> parseAnswers(std::string_view json);

// The answer about a download: for its kind and ID exactly as asked. nullptr when Themezer didn't answer for it.
const Answer* answerFor(std::span<const Answer> answers, const Download& download);
// The download of that name in the kind's folder, and the answer about it.
const Answer* answerFor(std::span<const Answer> answers, std::span<const Download> downloads, Kind kind,
                        std::string_view fileName);

// Gives each answered file without a version the answer's updatedAt as its first (never a newer item's: that one is
// set when the update is in).
void baseline(Versions& versions, std::span<const Download> downloads, std::span<const Answer> answers);

// Renames the kind's downloads that carry an old ID to the item's canonical name. Only a file that is its item's one
// copy on the SD card (by its canonical ID or the answers), the archive the kind it should be, its name free, and no folder of its stem
// beside it (a badge set's). The archive's contents stay as they are, and nothing is overwritten. Moves the versions
// with the files, and the downloads' names. Returns how many were renamed.
size_t rename(FileSystem& sd, Kind kind, std::vector<Download>& downloads, std::span<const Answer> answers,
              Versions& versions, const CancelToken& token);

// Whether an archive holds what the kind's folder takes: a theme, a splash, or badges.
bool holdsKind(std::shared_ptr<Reader> archive, Kind kind);

struct Updated
{
    std::string path;                 // where the new file is
    std::vector<std::string> deleted; // the item's other copies, taken off the SD card
    std::vector<std::string> kept;    // copies left because a folder of their name makes one badge set with them
};
// Puts an update in the kind's folder under the item's canonical name, then deletes the item's other copies there:
// files named by the item's canonical ID or that the same check answered with the item, of the size they had, and the
// right kind. Never the new file, nor a file Themezer didn't answer for under another ID, nor one with a folder of
// its stem beside it (see rename()).
// The file the new one replaces is kept as ".old" until the new one is in place; when it can't be, everything stays
// as it was. Sets the new file's version to the answer's.
Expected<Updated> install(FileSystem& sd, const Answer& answer, std::span<const Download> downloads,
                          std::span<const Answer> answers, Bytes archive, Versions& versions);

} // namespace tz::updates
