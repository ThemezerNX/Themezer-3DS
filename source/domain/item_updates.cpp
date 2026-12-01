// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#include "domain/item_updates.hpp"

#include "core/path.hpp"
#include "core/zip.hpp"
#include "domain/badges.hpp"
#include "domain/item_ids.hpp"
#include "domain/library.hpp"
#include "domain/splashes.hpp"

#include <algorithm>
#include <charconv>
#include <jansson.h>
#include <memory>

// updatedAt is in milliseconds, past 32 bits
static_assert(sizeof(json_int_t) >= sizeof(int64_t));

namespace tz::updates
{

namespace
{

// JavaScript's largest safe integer: Themezer drops a check's item whose version is past it, rename and all.
constexpr int64_t kMaxVersion = 9007199254740991;

bool validVersion(int64_t version)
{
    return version > 0 && version <= kMaxVersion;
}

struct JsonDelete
{
    void operator()(json_t* json) const { json_decref(json); }
};
using JsonPtr = std::unique_ptr<json_t, JsonDelete>;

std::string_view text(json_t* object, const char* key)
{
    const char* value = json_string_value(json_object_get(object, key));
    return value ? std::string_view(value) : std::string_view();
}

std::optional<Kind> parseKind(std::string_view name)
{
    for (Kind kind : kKinds)
        if (name == kindName(kind))
            return kind;
    return std::nullopt;
}

std::string pathOf(Kind kind, std::string_view fileName)
{
    return path::join(folderOf(kind), fileName);
}

const Download* downloadNamed(std::span<const Download> downloads, Kind kind, std::string_view fileName)
{
    for (const Download& download : downloads)
        if (download.kind == kind && path::equalsIgnoreCase(download.fileName, fileName))
            return &download;
    return nullptr;
}

// Whether a download is a copy of that item: its name carries the item's canonical ID itself, or the same check
// answered for its ID with the item. Themezer doesn't answer for an up-to-date file named by its current ID.
bool provenCopy(std::span<const Answer> answers, const Download* download, const std::string& id)
{
    if (!download)
        return false;
    if (path::equalsIgnoreCase(download->id, id))
        return true;
    const Answer* answer = answerFor(answers, *download);
    return answer && answer->id == id;
}

bool holdsKindAt(FileSystem& sd, const std::string& path, Kind kind)
{
    auto file = sd.open(path, OpenMode::Read);
    return file && holdsKind(std::shared_ptr<Reader>(std::move(*file)), kind);
}

} // namespace

const char* kindName(Kind kind)
{
    switch (kind)
    {
    case Kind::Themes:
        return "themes";
    case Kind::Splashes:
        return "splashes";
    case Kind::Badges:
        return "badges";
    }
    return "";
}

const char* folderOf(Kind kind)
{
    switch (kind)
    {
    case Kind::Themes:
        return library::kThemesRoot;
    case Kind::Splashes:
        return library::kSplashesRoot;
    case Kind::Badges:
        return library::kBadgesRoot;
    }
    return "";
}

const char* prefixOf(Kind kind)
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

std::vector<Download> findDownloads(FileSystem& sd, Kind kind)
{
    const auto entries = sd.list(folderOf(kind));
    if (!entries)
        return {};
    std::vector<Download> downloads;
    for (const auto& entry : *entries)
    {
        if (entry.isDirectory || entry.size == 0)
            continue;
        if (auto id = ids::themezerDownloadId(entry.name, prefixOf(kind)))
            downloads.push_back({kind, entry.name, std::move(*id), entry.size});
    }
    return downloads;
}

bool Versions::Less::operator()(std::string_view a, std::string_view b) const
{
    return path::compareIgnoreCase(a, b) < 0;
}

Versions Versions::parse(std::string_view text)
{
    Versions versions;
    while (!text.empty())
    {
        const size_t end = std::min(text.find('\n'), text.size());
        const std::string_view line = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        const size_t tab = line.find('\t');
        if (tab == std::string_view::npos || tab + 1 == line.size())
            continue;
        int64_t version = 0;
        const auto [at, error] = std::from_chars(line.data(), line.data() + tab, version);
        if (error == std::errc() && at == line.data() + tab && validVersion(version))
            versions.versions_[std::string(line.substr(tab + 1))] = version;
    }
    return versions;
}

std::string Versions::text() const
{
    std::string out;
    for (const auto& [path, version] : versions_)
        out += std::to_string(version) + '\t' + path + '\n';
    return out;
}

Versions Versions::load(FileSystem& sd, std::string_view path)
{
    auto bytes = sd.readFile(path, 4 * 1024 * 1024);
    if (!bytes)
    {
        Versions versions;
        if (bytes.error().code != Errc::NotFound)
            versions.unreadable_ = bytes.error();
        return versions;
    }
    return parse(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
}

Expected<void> Versions::save(FileSystem& sd, std::string_view path)
{
    if (unreadable_)
        return fail(*unreadable_);
    if (!changed_)
        return {};
    const std::string out = text();
    TZ_CHECK(sd.createDirectories(path::parent(path)));
    TZ_CHECK(sd.writeFile(path, ByteSpan(reinterpret_cast<const uint8_t*>(out.data()), out.size())));
    changed_ = false;
    return {};
}

void Versions::prune(FileSystem& sd)
{
    std::erase_if(versions_, [&](const auto& entry) {
        auto file = sd.stat(entry.first);
        const bool gone = !file && file.error().code == Errc::NotFound;
        changed_ = changed_ || gone;
        return gone;
    });
}

std::optional<int64_t> Versions::get(std::string_view path) const
{
    const auto at = versions_.find(path);
    return at == versions_.end() ? std::nullopt : std::optional<int64_t>(at->second);
}

void Versions::set(std::string_view path, int64_t version)
{
    // the newline and the tab would break the line
    if (path.find_first_of("\n\t") != std::string_view::npos || !validVersion(version))
        return;
    const auto at = versions_.find(path);
    if (at != versions_.end() && at->second == version)
        return;
    if (at != versions_.end())
        versions_.erase(at);
    versions_.emplace(std::string(path), version);
    changed_ = true;
}

void Versions::erase(std::string_view path)
{
    const auto at = versions_.find(path);
    if (at == versions_.end())
        return;
    versions_.erase(at);
    changed_ = true;
}

void Versions::move(std::string_view from, std::string_view to)
{
    const auto version = get(from);
    erase(from);
    if (version)
        set(to, *version);
    else
        erase(to);
}

std::vector<Query> queries(std::span<const Download> downloads, const Versions& versions)
{
    std::vector<Query> out;
    for (const Download& download : downloads)
    {
        const auto version = versions.get(pathOf(download.kind, download.fileName));
        auto same = std::ranges::find_if(out, [&](const Query& query) {
            return query.kind == download.kind && path::equalsIgnoreCase(query.id, download.id);
        });
        if (same == out.end())
            out.push_back({download.kind, download.id, version});
        else if (version && (!same->version || *version > *same->version))
            same->version = version;
    }
    return out;
}

std::string requestBody(std::span<const Query> queries)
{
    json_t* items = json_array();
    for (const Query& query : queries)
    {
        json_t* item = json_object();
        json_object_set_new(item, "kind", json_string(kindName(query.kind)));
        json_object_set_new(item, "id", json_string(query.id.c_str()));
        if (query.version && validVersion(*query.version))
            json_object_set_new(item, "version", json_integer(static_cast<json_int_t>(*query.version)));
        json_array_append_new(items, item);
    }
    const JsonPtr root(json_object());
    json_object_set_new(root.get(), "items", items);
    char* dumped = json_dumps(root.get(), JSON_COMPACT);
    std::string body = dumped ? dumped : "";
    std::free(dumped);
    return body;
}

Expected<std::vector<Answer>> parseAnswers(std::string_view json)
{
    json_error_t error;
    const JsonPtr root(json_loadb(json.data(), json.size(), 0, &error));
    if (!root)
        return fail(Errc::InvalidData, std::string("update check: ") + error.text);
    json_t* items = json_object_get(root.get(), "items");
    if (!json_is_array(items))
        return fail(Errc::InvalidData, "update check without items");
    std::vector<Answer> answers;
    size_t index;
    json_t* value;
    json_array_foreach(items, index, value)
    {
        json_t* item = json_object_get(value, "item");
        const auto kind = parseKind(text(value, "kind"));
        json_t* updatedAt = json_object_get(value, "updatedAt");
        if (!kind || !json_is_object(item) || !json_is_integer(updatedAt) || !validVersion(json_integer_value(updatedAt)))
            continue;
        Answer answer;
        answer.kind = *kind;
        answer.asked = text(value, "asked");
        answer.newer = json_is_true(json_object_get(value, "newer"));
        answer.updatedAt = json_integer_value(updatedAt);
        auto id = ids::themezerPublishedId(text(item, "hexId"));
        if (!id)
            id = ids::themezerPublishedId(text(item, "id"));
        answer.legacyId = ids::themezerPublishedId(text(item, "legacyHexId")).value_or("");
        answer.name = text(item, "name");
        answer.author = text(item, "author");
        answer.downloadUrl = text(item, "downloadUrl");
        std::string_view filename = text(item, "canonicalFilename");
        if (filename.empty())
            filename = text(item, "filename");
        if (answer.asked.empty() || !id || answer.downloadUrl.empty() || filename.empty())
            continue;
        answer.id = std::move(*id);
        answer.filename = ids::normalizeThemezerZipFilename(filename, answer.id);
        answers.push_back(std::move(answer));
    }
    return answers;
}

const Answer* answerFor(std::span<const Answer> answers, const Download& download)
{
    for (const Answer& answer : answers)
        if (answer.kind == download.kind && path::equalsIgnoreCase(answer.asked, download.id))
            return &answer;
    return nullptr;
}

const Answer* answerFor(std::span<const Answer> answers, std::span<const Download> downloads, Kind kind,
                        std::string_view fileName)
{
    const Download* download = downloadNamed(downloads, kind, fileName);
    return download ? answerFor(answers, *download) : nullptr;
}

void baseline(Versions& versions, std::span<const Download> downloads, std::span<const Answer> answers)
{
    for (const Download& download : downloads)
    {
        const Answer* answer = answerFor(answers, download);
        const std::string path = pathOf(download.kind, download.fileName);
        if (answer && !answer->newer && !versions.get(path))
            versions.set(path, answer->updatedAt);
    }
}

size_t rename(FileSystem& sd, Kind kind, std::vector<Download>& downloads, std::span<const Answer> answers,
              Versions& versions, const CancelToken& token)
{
    const auto entries = sd.list(folderOf(kind));
    if (!entries || token.cancelled())
        return 0;

    // Both the files and the planned names, by their FAT names: a name wanted twice, or taken, is left for the user.
    struct NameLess
    {
        bool operator()(std::string_view a, std::string_view b) const { return path::compareIgnoreCase(a, b) < 0; }
    };
    std::map<std::string, size_t, NameLess> names;
    for (const auto& entry : *entries)
        ++names[entry.name];
    std::vector<std::pair<Download*, std::string>> planned;
    for (Download& download : downloads)
    {
        const Answer* answer = download.kind == kind ? answerFor(answers, download) : nullptr;
        if (!answer || path::equalsIgnoreCase(answer->asked, answer->id) || answer->filename.empty() ||
            path::equalsIgnoreCase(answer->filename, download.fileName))
            continue;
        // its item's one copy on the SD card
        if (std::ranges::count_if(downloads, [&](const Download& other) {
                return other.kind == kind && provenCopy(answers, &other, answer->id);
            }) != 1)
            continue;
        // badges::findSets() takes a folder of the zip's stem for the same set, when the name doesn't parse
        const auto stem = path::stem(download.fileName);
        if (std::ranges::any_of(*entries, [&](const DirEntry& entry) {
                return entry.isDirectory && path::equalsIgnoreCase(entry.name, stem);
            }))
            continue;
        ++names[answer->filename];
        planned.emplace_back(&download, answer->filename);
    }

    size_t renamed = 0;
    for (auto& [download, name] : planned)
    {
        if (token.cancelled())
            break;
        if (names.at(name) != 1)
            continue;
        const std::string source = pathOf(kind, download->fileName);
        const auto entry = sd.stat(source);
        if (!entry || entry->isDirectory || entry->size != download->size || !holdsKindAt(sd, source, kind))
            continue;
        const std::string target = pathOf(kind, name);
        const auto occupied = sd.stat(target);
        if (occupied || occupied.error().code != Errc::NotFound || token.cancelled() || !sd.rename(source, target))
            continue;
        versions.move(source, target);
        download->fileName = name;
        ++renamed;
    }
    return renamed;
}

bool holdsKind(std::shared_ptr<Reader> archive, Kind kind)
{
    // The central directory says what it is, without reading the files in it.
    const auto zip = ZipArchive::open(std::move(archive));
    if (!zip)
        return false;
    const auto hasFile = [&](std::string_view name) {
        const ZipEntry* entry = zip->find(name);
        return entry && entry->size > 0;
    };
    const bool theme = hasFile("body_LZ.bin");
    const bool splash = hasFile(splashes::kTopName) || hasFile(splashes::kBottomName);
    if (kind == Kind::Themes)
        return theme && !splash;
    if (kind == Kind::Splashes)
        return splash && !theme;
    if (theme || splash)
        return false;
    return std::ranges::any_of(zip->entries(), [](const ZipEntry& entry) {
        const auto name = path::filename(entry.name);
        if (entry.isDirectory() || !entry.size || !path::hasExtension(name, "png") ||
            path::equalsIgnoreCase(name, badges::kSetIconName) || path::equalsIgnoreCase(name, "preview.png"))
            return false;
        return std::ranges::none_of(path::split(entry.name), [](std::string_view part) {
            return part.starts_with('.') || path::equalsIgnoreCase(part, "__MACOSX");
        });
    });
}

Expected<Updated> install(FileSystem& sd, const Answer& answer, std::span<const Download> downloads,
                          std::span<const Answer> answers, Bytes archive, Versions& versions)
{
    const Kind kind = answer.kind;
    auto reader = std::make_shared<MemoryReader>(std::move(archive));
    if (!holdsKind(reader, kind))
        return fail(Errc::InvalidData, std::string("the update isn't one of the ") + kindName(kind));
    if (answer.filename.empty())
        return fail(Errc::InvalidData, "the update has no file name");
    const std::string target = pathOf(kind, answer.filename);
    TZ_CHECK(sd.createDirectories(folderOf(kind)));
    // A file of the folder is a copy of the item when its name carries the item's canonical ID, or when the check
    // answered for its ID with the item and it has the size it had then.
    const auto isCopy = [&](const DirEntry& entry) {
        const auto id = ids::themezerDownloadId(entry.name, prefixOf(kind));
        if (entry.isDirectory || !id)
            return false;
        if (path::equalsIgnoreCase(*id, answer.id))
            return true;
        const Download* download = downloadNamed(downloads, kind, entry.name);
        return download && download->size == entry.size && provenCopy(answers, download, answer.id);
    };

    // A file of the new one's name is replaced only when it is a copy of the item.
    auto existing = sd.stat(target);
    if (!existing && existing.error().code != Errc::NotFound)
        return fail(existing.error());
    const bool replace = existing.has_value();
    if (replace && (!isCopy(*existing) || !holdsKindAt(sd, target, kind)))
        return fail(Errc::Busy, "another file has the update's name");

    const std::string part = target + ".part";
    const std::string old = target + ".old";
    if (auto written = sd.writeFile(part, reader->bytes()); !written)
    {
        (void)sd.removeFile(part);
        return fail(written.error());
    }
    if (replace)
    {
        if (auto moved = sd.rename(target, old); !moved)
        {
            (void)sd.removeFile(part);
            return fail(moved.error());
        }
    }
    if (auto placed = sd.rename(part, target); !placed)
    {
        if (replace)
            (void)sd.rename(old, target);
        (void)sd.removeFile(part);
        return fail(placed.error());
    }
    if (replace)
        (void)sd.removeFile(old);
    versions.set(target, answer.updatedAt);

    // then the item's other copies, now that the new one is in
    Updated updated{target, {}};
    const auto entries = sd.list(folderOf(kind));
    if (!entries)
        return updated;
    for (const DirEntry& entry : *entries)
    {
        if (path::equalsIgnoreCase(entry.name, answer.filename) || !isCopy(entry))
            continue;
        const std::string copy = pathOf(kind, entry.name);
        const auto stem = path::stem(entry.name);
        if (std::ranges::any_of(*entries, [&](const DirEntry& other) {
                return other.isDirectory && path::equalsIgnoreCase(other.name, stem);
            }))
        {
            updated.kept.push_back(copy);
            continue;
        }
        if (!holdsKindAt(sd, copy, kind) || !sd.removeFile(copy))
            continue;
        versions.erase(copy);
        updated.deleted.push_back(copy);
    }
    return updated;
}

} // namespace tz::updates
