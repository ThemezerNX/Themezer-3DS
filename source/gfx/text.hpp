// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

// Text in the console's own font, which covers every language the console shows plus its button symbols.

#pragma once

#include "gfx/palette.hpp"

#include <string>
#include <string_view>
#include <vector>

struct C2D_Font_s; // citro2d's

namespace tz::gfx
{

enum class Align : uint8_t
{
    Left,
    Center,
    Right,
};

void initText(int language);
// The font has the letters of initText()'s language: it isn't when its region's font didn't load (an emulator without
// the console's system archives, or no memory left).
bool hasLanguageFont();

// The font of a language other than the app's, for a few texts in it (a dialog's): its region's system font when the
// app's font is another region's, loaded while it lives (a Chinese or Korean one takes megabytes of linear memory).
class OtherFont
{
public:
    explicit OtherFont(int language);
    ~OtherFont();
    OtherFont(const OtherFont&) = delete;
    OtherFont& operator=(const OtherFont&) = delete;
    // Its letters can be drawn: the app's font has them, or the other one loaded and left enough memory.
    bool usable() const { return usable_; }

    // drawText and the others draw with it while one lives (and is usable)
    class Scope
    {
    public:
        explicit Scope(const OtherFont& other);
        ~Scope();
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;

    private:
        C2D_Font_s* saved_;
        bool swaps_;
    };

private:
    C2D_Font_s* font_ = nullptr; // nullptr for the console's
    bool usable_ = false;
    bool swaps_ = false; // it isn't the app's
};
void exitText();
void beginTextFrame();

float textWidth(std::string_view text, float size);
float lineHeight(float size);
// The y to draw a line at so the middle of its capitals is at middle: what centres text in a box and lines it up
// with icons centred on the same middle.
float textTop(float middle, float size);
// The middle of the capitals of a line drawn at top.
float textMiddle(float top, float size);

// One line, with y at its top, cut short with "…" to fit maxWidth (0 for no limit). x is the left edge, the centre
// or the right edge depending on align. It's drawn from a whole pixel, which keeps it sharp. Returns the width drawn.
float drawText(std::string_view text, float x, float y, float size, Color color, Align align = Align::Left,
               float maxWidth = 0);

// A language's name in itself (core/language), as drawText. One in Chinese, Japanese or Korean is drawn with the
// app's own font of those names, as the console's may not have their letters.
float drawLanguageName(std::string_view name, float x, float y, float size, Color color, Align align = Align::Left);

// Wrapped to width, at most maxLines lines (0 for no limit; the last one ends in "…" when cut).
// Returns the height drawn.
float drawWrapped(std::string_view text, float x, float y, float width, float size, Color color, int maxLines = 0,
                  Align align = Align::Left, float lineSpacing = 1.0f);

// While one lives, text is drawn with a dark shadow under it, to read it on a picture.
class TextShadow
{
public:
    TextShadow();
    ~TextShadow();
    TextShadow(const TextShadow&) = delete;
    TextShadow& operator=(const TextShadow&) = delete;
};

std::string ellipsize(std::string_view text, float maxWidth, float size);
std::vector<std::string> wrap(std::string_view text, float width, float size, int maxLines = 0);

// The console font's button symbols, for hints. It has none for START and SELECT.
namespace glyph
{
constexpr const char* kA = "\uE000";
constexpr const char* kB = "\uE001";
constexpr const char* kX = "\uE002";
constexpr const char* kY = "\uE003";
constexpr const char* kL = "\uE004";
constexpr const char* kR = "\uE005";
constexpr const char* kDpad = "\uE006";
constexpr const char* kDpadUp = "\uE079";
constexpr const char* kDpadDown = "\uE07A";
constexpr const char* kDpadLeft = "\uE07B";
constexpr const char* kDpadRight = "\uE07C";
constexpr const char* kDpadUpDown = "\uE07D";
constexpr const char* kDpadLeftRight = "\uE07E";
} // namespace glyph

} // namespace tz::gfx
