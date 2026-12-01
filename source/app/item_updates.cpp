// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

// The item update check at the start: asks Themezer about the SD card's downloads, gives files their first version,
// renames those with an old ID to their item's canonical name, and keeps the answers for the pages to mark newer items.

#include "app/app.hpp"
#include "core/path.hpp"
#include "services/themezer.hpp"
#include "sys/jobs.hpp"
#include "sys/log.hpp"

#include <algorithm>
#include <array>
#include <memory>

namespace tz
{

namespace
{

App::Folder appFolder(updates::Kind kind)
{
    return kind == updates::Kind::Themes ? App::Folder::Themes
                                         : (kind == updates::Kind::Splashes ? App::Folder::Splashes : App::Folder::Badges);
}

struct Checked
{
    App::ItemUpdates updates;
    std::array<size_t, std::size(updates::kKinds)> renamed{};
};

} // namespace

void App::checkItemUpdates()
{
    struct Scan
    {
        std::vector<updates::Download> downloads;
        std::vector<updates::Query> queries;
    };
    jobs::async(
        Lane::Io,
        [this](const CancelToken& token) {
            auto scan = std::make_shared<Scan>();
            for (updates::Kind kind : updates::kKinds)
            {
                if (token.cancelled())
                    break;
                std::ranges::move(updates::findDownloads(sd(), kind), std::back_inserter(scan->downloads));
            }
            scan->queries = updates::queries(scan->downloads, updates::Versions::load(sd(), kItemVersionsPath));
            return scan;
        },
        [this](std::shared_ptr<Scan> scan) {
            if (scan->queries.empty())
                return;
            jobs::async(
                Lane::Background,
                [scan](const CancelToken& token) {
                    net::Client client;
                    return themezer::checkUpdates(client, scan->queries, token);
                },
                [this, scan](Expected<std::vector<updates::Answer>> answers) {
                    // offline, or a server without the check: nothing changes, and the next start asks again
                    if (!answers)
                    {
                        log::writeError("item update check", answers.error());
                        return;
                    }
                    jobs::async(
                        Lane::Io,
                        [this, scan, answers = std::move(*answers)](const CancelToken& token) mutable {
                            Checked checked;
                            // read again: a download since the scan may have changed them
                            auto versions = updates::Versions::load(sd(), kItemVersionsPath);
                            versions.prune(sd());
                            updates::baseline(versions, scan->downloads, answers);
                            for (size_t i = 0; i < std::size(updates::kKinds); ++i)
                                checked.renamed[i] = updates::rename(sd(), updates::kKinds[i], scan->downloads,
                                                                     answers, versions, token);
                            if (auto saved = versions.save(sd(), kItemVersionsPath); !saved)
                                log::writeError("item versions", saved.error());
                            checked.updates = {std::move(scan->downloads), std::move(answers)};
                            return checked;
                        },
                        [this](Checked checked) {
                            const size_t newer = std::ranges::count_if(
                                checked.updates.answers, [](const updates::Answer& answer) { return answer.newer; });
                            LOG_INFO("item updates: %zu downloads, %zu answers, %zu newer", checked.updates.downloads.size(),
                                     checked.updates.answers.size(), newer);
                            itemUpdates_ = std::move(checked.updates);
                            anyNewer_ = newer > 0;
                            for (size_t i = 0; i < std::size(updates::kKinds); ++i)
                            {
                                if (!checked.renamed[i])
                                    continue;
                                LOG_INFO("item updates: %zu renamed in %s", checked.renamed[i],
                                         updates::folderOf(updates::kKinds[i]));
                                folderChanged(appFolder(updates::kKinds[i]));
                            }
                        },
                        -10);
                },
                -10);
        },
        -10);
}

const updates::Answer* App::newerItemOf(updates::Kind kind, std::string_view fileName) const
{
    if (!anyNewer_)
        return nullptr;
    const updates::Answer* answer =
        updates::answerFor(itemUpdates_.answers, itemUpdates_.downloads, kind, fileName);
    return answer && answer->newer ? answer : nullptr;
}

std::vector<updates::Answer> App::newerItems() const
{
    std::vector<updates::Answer> items;
    for (const updates::Download& download : itemUpdates_.downloads)
    {
        const updates::Answer* answer = updates::answerFor(itemUpdates_.answers, download);
        if (answer && answer->newer && std::ranges::none_of(items, [&](const updates::Answer& item) {
                return item.kind == answer->kind && item.id == answer->id;
            }))
            items.push_back(*answer);
    }
    return items;
}

void App::itemsUpdated(const std::vector<std::string>& ids)
{
    std::erase_if(itemUpdates_.answers, [&](const updates::Answer& answer) {
        return std::ranges::find(ids, answer.id) != ids.end();
    });
    anyNewer_ = std::ranges::any_of(itemUpdates_.answers, [](const updates::Answer& answer) { return answer.newer; });
}

void App::downloadSaved(std::string_view path)
{
    std::erase_if(itemUpdates_.downloads, [&](const updates::Download& download) {
        return path::equalsIgnoreCase(path::join(updates::folderOf(download.kind), download.fileName), path);
    });
}

} // namespace tz
