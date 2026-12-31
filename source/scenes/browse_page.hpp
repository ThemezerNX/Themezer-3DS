// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#pragma once

#include "gfx/icon_atlas.hpp"
#include "scenes/page.hpp"
#include "scenes/preview_scene.hpp"
#include "scenes/previews.hpp"
#include "scenes/qr_view.hpp"
#include "services/catalog.hpp"
#include "sys/jobs.hpp"
#include "sys/net.hpp"
#include "ui/list_view.hpp"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace tz::scenes
{

// A site's catalogue, Themezer's or ThemePlaza's: themes, splash screens and badge sets, searched and browsed a page
// at a time (the next page loads as the list nears its end), with icons and previews downloaded as they're looked at.
// A last tab scans QR codes, or takes an item's ID typed in. The START menu switches between the sites.
class BrowsePage final : public Page
{
public:
    BrowsePage();
    ~BrowsePage() override;

    ui::Tab tab() const override;
    gfx::Accent accent() const override;
    void onShow() override;
    void onHide() override;
    void tick(float dt) override;
    void update(ui::Input& input, float dt) override;
    void drawTop() override;
    float topCover() const override;
    void drawBottom(float top, float bottom) override;
    std::vector<ui::Hint> hints() const override;
    std::optional<std::shared_ptr<gfx::Picture>> backdrop() const override;
    std::vector<ui::Action> menuActions() override;

    // Its tabs, which the home scene shows when it's online: the kinds, then the QR code scanner.
    std::vector<ui::Tab> tabs() const;
    void selectTab(int tab);

private:
    struct Entry
    {
        catalog::Item item;
        uint64_t key = 0;
        bool iconRequested = false;  // the icon, or the details with it
        bool iconShown = false;      // it went into the atlas, which may have made room for others since
        uint8_t detailsFailures = 0; // tried again when it comes into view, a few times
        bool onSd = false;           // already downloaded
        std::optional<bool> plazaMusic; // checked when selected
        std::shared_ptr<gfx::Picture> thumbHash; // the site's ThumbHash of the preview, drawn, for the backdrop

        bool hasMusic() const { return !item.audioUrl.empty() || plazaMusic.value_or(false); }
    };

    enum class State : uint8_t
    {
        Idle,
        Loading,
        Ready,
        Failed,
    };

    void reload();
    // Pulled down: the first page again, the list there staying until it comes.
    void refresh();
    void fetchPage(int page);
    bool hasMore() const;
    void requestIcons();
    void checkOnSd(size_t from);
    void search();
    void openFilter(); // X: searching and the order
    void chooseOrder();
    void switchKind(catalog::Kind kind);
    void switchSource(catalog::Source source);
    void openActions();
    void download(Entry& entry, bool install);
    void openPreview(Entry& entry);
    PreviewSource previewOf(Entry& entry);
    void fetchNearTheEnd();
    void drawDetails(const Entry& entry);
    bool scanningTab() const;
    void downloadScanned(const std::string& text);
    void enterId();
    // Where the list starts, below the search when there is one.
    float listTop(float top) const;
    Entry* selected();
    Entry* find(uint64_t key);

    catalog::Source source_;
    catalog::Kind kind_ = catalog::Kind::Themes;
    std::string query_;
    State state_ = State::Idle;
    std::string error_;
    std::vector<Entry> entries_;
    int page_ = 0;
    int pages_ = 1;
    bool fetching_ = false;
    ui::ListView list_;
    gfx::IconAtlas atlas_;
    Previews previews_;
    JobGuard musicCheck_;
    uint64_t musicCheckKey_ = 0;
    CancelToken token_; // cancelled when the page goes, or when the list is replaced
    // used only on the network lane's one worker, so never by two threads at once
    std::shared_ptr<net::Client> client_ = std::make_shared<net::Client>();
    // the same, on the icons lane: its own connection, so icons load while a preview downloads
    std::shared_ptr<net::Client> iconClient_ = std::make_shared<net::Client>();
    // icons asked for and not there yet (see requestIcons())
    int iconsInFlight_ = 0;
    bool refreshing_ = false; // the first page is loading again for a pull, over the list there
    // the next page failed: what went wrong, and when it's tried again
    std::string moreError_;
    uint64_t moreRetryAt_ = 0;
    int tab_ = 0;
    bool shown_ = false;
    QrView qr_;
    // the folders' generations last checked for downloads, by App::Folder
    uint32_t seenGenerations_[3] = {};
};

} // namespace tz::scenes
