// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#include "gfx/text.hpp"

#include "core/utf.hpp"
#include "gfx/renderer.hpp"
#include "sys/log.hpp"

#include <3ds.h>
#include <citro2d.h>
#include <cmath>
#include <unordered_map>

namespace tz::gfx
{

namespace
{

constexpr size_t kFrameGlyphs = 6144;
constexpr size_t kCacheLimit = 384;
constexpr const char* kEllipsis = "…";

C2D_TextBuf frameBuffer = nullptr;
// the console's own font (nullptr), or the one of the app's language's region, which consoles from elsewhere have too
// but don't use: a European console's hasn't got Chinese and Korean letters, nor may theirs have another language's
C2D_Font font = nullptr;
bool haveFont = false;
bool languageFont = true; // font is the language's, or the console's has its letters
// citro2d draws a font scaled to 30 pixels a line (its cells' height): the console's own is, the others aren't
float fontScale = 1.0f;
// the font's measures at size 1: its line, and the middle of its capitals below the line's top (the console's font
// has its baseline 25 pixels down and capitals 19 pixels high)
float baseLineFeed = 30.0f;
float capitalsMiddle = 15.5f;
float baseline = 25.0f;

// romfs:/extra-letters.bcfnt (tools/font): the language names' letters in CJK and Latin-1, and the ones Polish, Turkish
// and Ukrainian need beyond the console languages', which a console's font may not have; loaded the first time one is
// drawn
C2D_Font namesFont = nullptr;
bool namesFontTried = false;
float namesScale = 1.0f;
float namesBaseline = 25.0f;
// a letter from it in the app's text is drawn this much bigger: its capitals are 14 pixels high (Noto Sans', 0.714 of
// its 20-pixel em), the console font's 19
constexpr float kExtraScale = 19.0f / 14.3f;

// Results of ellipsize and wrap, which lists ask for every frame with the same arguments.
std::unordered_map<std::string, std::string> ellipsized;
std::unordered_map<std::string, std::vector<std::string>> wrapped;

std::string cacheKey(std::string_view text, float width, float size, int lines)
{
    std::string key;
    key.reserve(text.size() + 24);
    key.append(reinterpret_cast<const char*>(&width), sizeof(width));
    key.append(reinterpret_cast<const char*>(&size), sizeof(size));
    key.append(reinterpret_cast<const char*>(&lines), sizeof(lines));
    key.append(text);
    return key;
}

float advance(C2D_Font from, float scale, char32_t codePoint, float size)
{
    const charWidthInfo_s* info = C2D_FontGetCharWidthInfo(from, C2D_FontGlyphIndexFromCodePoint(from, codePoint));
    return info ? info->charWidth * scale * size : 0.0f;
}

C2D_Font languageNamesFont();

// whether the font hasn't got the letter and extra-letters.bcfnt has: asked for each letter drawn, so remembered
std::unordered_map<char32_t, bool> extraLetters;
bool anyExtra = false; // one of them is from there

bool fromExtra(char32_t codePoint)
{
    if (codePoint < 0x80 || !haveFont)
        return false;
    auto [at, added] = extraLetters.try_emplace(codePoint, false);
    if (added && C2D_FontGlyphIndexFromCodePoint(font, codePoint) == C2D_FontGetInfo(font)->alterCharIndex)
    {
        C2D_Font extra = languageNamesFont();
        at->second = extra && C2D_FontGlyphIndexFromCodePoint(extra, codePoint) != C2D_FontGetInfo(extra)->alterCharIndex;
        anyExtra = anyExtra || at->second;
    }
    return at->second;
}

float advance(char32_t codePoint, float size)
{
    if (!haveFont)
        return 8.0f * size;
    if (fromExtra(codePoint))
        return advance(namesFont, namesScale, codePoint, size * kExtraScale);
    return advance(font, fontScale, codePoint, size);
}

bool breaksAnywhere(char32_t c)
{
    // CJK text has no spaces between words: a line can break between any two characters
    return (c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xAC00 && c <= 0xD7AF) || (c >= 0xF900 && c <= 0xFAFF) ||
           (c >= 0xFF00 && c <= 0xFFEF);
}

// the region of the system font a console of the region has: theirs for China, Korea and Taiwan, one for the others
CFG_Region fontRegion(CFG_Region region)
{
    return region == CFG_REGION_CHN || region == CFG_REGION_KOR || region == CFG_REGION_TWN ? region : CFG_REGION_USA;
}

// JPN, USA, EUR and AUS consoles share one font: the language's own region's, or one of theirs
CFG_Region languageRegion(int language)
{
    return language == CFG_LANGUAGE_ZH   ? CFG_REGION_CHN
           : language == CFG_LANGUAGE_TW ? CFG_REGION_TWN
           : language == CFG_LANGUAGE_KO ? CFG_REGION_KOR
                                         : CFG_REGION_USA;
}

CFG_Region consoleFontRegion()
{
    u8 region = CFG_REGION_USA;
    CFGU_SecureInfoGetRegion(&region);
    return fontRegion(static_cast<CFG_Region>(region));
}

// font's region (fontRegion)
CFG_Region shownRegion = CFG_REGION_USA;

// Draws with from (nullptr for the console's), with its measures; what was measured in another goes.
void useFont(C2D_Font from)
{
    font = from;
    const FINF_s* info = C2D_FontGetInfo(font);
    fontScale = 30.0f / info->tglp->cellHeight;
    baseLineFeed = info->lineFeed * fontScale;
    baseline = info->tglp->baselinePos * fontScale;
    capitalsMiddle = baseline - baseline * 0.76f / 2;
    extraLetters.clear();
    anyExtra = false;
    ellipsized.clear();
    wrapped.clear();
}

// TextShadows alive
int shadows = 0;

// width: the line's, measured in the font (citro2d draws each font scaled to 30 pixels a line)
void drawLine(std::string_view line, float x, float y, float size, Color color, Align align, C2D_Font from,
              float width)
{
    if (line.empty() || !frameBuffer)
        return;
    C2D_Text text;
    const std::string copy(line); // C2D wants a terminated string
    C2D_TextFontParse(&text, from, frameBuffer, copy.c_str());
    if (align == Align::Center)
        x -= width / 2;
    else if (align == Align::Right)
        x -= width;
    color = faded(color);
    // parsed once and drawn twice, as the frame has room for so many glyphs
    if (shadows > 0)
        C2D_DrawText(&text, C2D_WithColor, std::round(x) + 1, std::round(y) + 1, 0.0f, size, size,
                     withAlpha(rgba(0, 0, 0, 200), static_cast<float>(color >> 24) / 255.0f));
    C2D_DrawText(&text, C2D_WithColor, std::round(x), std::round(y), 0.0f, size, size, color);
}

void drawLine(std::string_view line, float x, float y, float size, Color color, Align align)
{
    const float width = textWidth(line, size);
    if (!anyExtra)
        return drawLine(line, x, y, size, color, align, font, width);
    if (align == Align::Center)
        x -= width / 2;
    else if (align == Align::Right)
        x -= width;
    // in runs of the font and of the extra letters, the latter on the font's baseline
    size_t start = 0, i = 0;
    bool extra = false;
    float runWidth = 0;
    while (start < line.size())
    {
        const size_t at = i;
        const char32_t c = i < line.size() ? utf::decodeNext(line, i) : 0;
        const bool cExtra = c && fromExtra(c);
        if (c && (at == start || cExtra == extra))
        {
            extra = cExtra;
            runWidth += advance(c, size);
            continue;
        }
        const std::string_view run = line.substr(start, at - start);
        if (extra)
            drawLine(run, x, y + (baseline - namesBaseline * kExtraScale) * size, size * kExtraScale, color, Align::Left,
                     namesFont, runWidth);
        else
            drawLine(run, x, y, size, color, Align::Left, font, runWidth);
        x += runWidth;
        start = at;
        i = at;
        runWidth = 0;
    }
}

bool hasCjk(std::string_view text)
{
    size_t i = 0;
    while (i < text.size())
        if (utf::decodeNext(text, i) >= 0x2E80) // tools/font/names.py's FIRST_CJK
            return true;
    return false;
}

C2D_Font languageNamesFont()
{
    if (!namesFontTried)
    {
        namesFontTried = true;
        namesFont = C2D_FontLoad("romfs:/extra-letters.bcfnt");
        if (namesFont)
        {
            const FINF_s* info = C2D_FontGetInfo(namesFont);
            namesScale = 30.0f / info->tglp->cellHeight;
            namesBaseline = info->tglp->baselinePos * namesScale;
        }
        else
        {
            LOG_WARN("font: the extra letters' didn't load");
        }
    }
    return namesFont;
}

} // namespace

TextShadow::TextShadow()
{
    ++shadows;
}

TextShadow::~TextShadow()
{
    --shadows;
}

void initText(int language)
{
    frameBuffer = C2D_TextBufNew(kFrameGlyphs);
    fontEnsureMapped();
    const CFG_Region region = languageRegion(language);
    // nullptr for the console's own region's, which is the system font; also a Chinese or Korean console's font for
    // another language, whose letters it hasn't all got
    font = C2D_FontLoadSystem(region);
    shownRegion = font ? region : consoleFontRegion();
    languageFont = font || consoleFontRegion() == fontRegion(region);
    if (!languageFont)
        LOG_WARN("font: region %d's didn't load, %lu bytes of linear memory free", region,
                 static_cast<unsigned long>(linearSpaceFree()));
    haveFont = font || fontGetSystemFont();
    if (haveFont)
    {
        useFont(font);
        const FINF_s* info = C2D_FontGetInfo(font);
        // the console's own also when its system archives haven't got the other (emulators)
        LOG_INFO("font: %s, cells %u high, baseline %u, lines %d", font ? "the language's region's" : "the console's",
                 info->tglp->cellHeight, info->tglp->baselinePos, info->lineFeed);
    }
}

OtherFont::OtherFont(int language)
{
    // the linear memory left after loading one, for the music, the sounds and the pictures
    constexpr size_t kKeepFree = 2 * 1024 * 1024;
    const CFG_Region region = fontRegion(languageRegion(language));
    if (!haveFont || region == shownRegion)
    {
        usable_ = haveFont;
        return;
    }
    swaps_ = usable_ = true;
    if (region == consoleFontRegion())
        return; // the console's, mapped already
    const size_t before = linearSpaceFree();
    C2D_Font loaded = C2D_FontLoadSystem(region);
    if (loaded && linearSpaceFree() < kKeepFree)
    {
        C2D_FontFree(loaded);
        loaded = nullptr;
    }
    LOG_INFO("font: region %d's for another language %s, %lu bytes of linear memory", region,
             loaded ? "loaded" : "didn't load", static_cast<unsigned long>(before - linearSpaceFree()));
    font_ = loaded;
    swaps_ = usable_ = loaded != nullptr;
}

OtherFont::~OtherFont()
{
    if (font_)
        C2D_FontFree(font_);
}

OtherFont::Scope::Scope(const OtherFont& other) : saved_(font), swaps_(other.swaps_)
{
    if (swaps_)
        useFont(other.font_);
}

OtherFont::Scope::~Scope()
{
    if (swaps_)
        useFont(saved_);
}

bool hasLanguageFont()
{
    return languageFont;
}

void exitText()
{
    if (frameBuffer)
        C2D_TextBufDelete(frameBuffer);
    frameBuffer = nullptr;
    if (font)
        C2D_FontFree(font);
    font = nullptr;
    if (namesFont)
        C2D_FontFree(namesFont);
    namesFont = nullptr;
    namesFontTried = false;
    extraLetters.clear();
    anyExtra = false;
}

void beginTextFrame()
{
    if (frameBuffer)
        C2D_TextBufClear(frameBuffer);
    if (ellipsized.size() > kCacheLimit)
        ellipsized.clear();
    if (wrapped.size() > kCacheLimit)
        wrapped.clear();
}

float lineHeight(float size)
{
    return baseLineFeed * size;
}

float textTop(float middle, float size)
{
    return std::round(middle - capitalsMiddle * size);
}

float textMiddle(float top, float size)
{
    return top + capitalsMiddle * size;
}

float textWidth(std::string_view text, float size)
{
    float width = 0;
    size_t i = 0;
    while (i < text.size())
        width += advance(utf::decodeNext(text, i), size);
    return width;
}

std::string ellipsize(std::string_view text, float maxWidth, float size)
{
    if (maxWidth <= 0)
        return std::string(text);
    const std::string key = cacheKey(text, maxWidth, size, 0);
    if (auto it = ellipsized.find(key); it != ellipsized.end())
        return it->second;

    std::string result;
    if (textWidth(text, size) <= maxWidth)
    {
        result = text;
    }
    else
    {
        const float room = maxWidth - textWidth(kEllipsis, size);
        float width = 0;
        size_t i = 0;
        size_t end = 0;
        while (i < text.size())
        {
            const float w = advance(utf::decodeNext(text, i), size);
            if (width + w > room)
                break;
            width += w;
            end = i;
        }
        // no space before the ellipsis
        while (end > 0 && text[end - 1] == ' ')
            --end;
        result = std::string(text.substr(0, end)) + kEllipsis;
    }
    ellipsized.emplace(key, result);
    return result;
}

std::vector<std::string> wrap(std::string_view text, float width, float size, int maxLines)
{
    const std::string key = cacheKey(text, width, size, maxLines);
    if (auto it = wrapped.find(key); it != wrapped.end())
        return it->second;

    std::vector<std::string> lines;
    std::string line;
    float lineWidth = 0;
    // where the current line could break: after its last space
    size_t breakAt = std::string::npos;
    float widthAtBreak = 0;

    auto flush = [&](std::string text) {
        while (!text.empty() && text.back() == ' ')
            text.pop_back();
        lines.push_back(std::move(text));
    };

    size_t i = 0;
    while (i < text.size())
    {
        const size_t start = i;
        const char32_t c = utf::decodeNext(text, i);
        if (c == '\n')
        {
            flush(std::move(line));
            line.clear();
            lineWidth = 0;
            breakAt = std::string::npos;
            continue;
        }
        const float w = advance(c, size);
        if (lineWidth + w > width && !line.empty())
        {
            if (breakAt != std::string::npos && c != ' ')
            {
                // carry the last word over to the next line
                std::string rest = line.substr(breakAt);
                line.resize(breakAt);
                flush(std::move(line));
                line = std::move(rest);
                lineWidth -= widthAtBreak;
            }
            else
            {
                flush(std::move(line));
                line.clear();
                lineWidth = 0;
            }
            breakAt = std::string::npos;
            if (c == ' ')
                continue; // no space at the start of a line
        }
        line.append(text.substr(start, i - start));
        lineWidth += w;
        if (c == ' ' || breaksAnywhere(c))
        {
            breakAt = line.size();
            widthAtBreak = lineWidth;
        }
    }
    if (!line.empty())
        flush(std::move(line));

    if (maxLines > 0 && static_cast<int>(lines.size()) > maxLines)
    {
        lines.resize(maxLines);
        // the last line ends in "…": shorten it until both fit
        std::string& last = lines.back();
        const float room = width - textWidth(kEllipsis, size);
        while (!last.empty() && (textWidth(last, size) > room || last.back() == ' '))
        {
            while (!last.empty() && (static_cast<unsigned char>(last.back()) & 0xC0) == 0x80)
                last.pop_back();
            if (!last.empty())
                last.pop_back();
        }
        last += kEllipsis;
    }
    wrapped.emplace(key, lines);
    return lines;
}

float drawText(std::string_view text, float x, float y, float size, Color color, Align align, float maxWidth)
{
    const std::string shown = maxWidth > 0 ? ellipsize(text, maxWidth, size) : std::string(text);
    drawLine(shown, x, y, size, color, align);
    return textWidth(shown, size);
}

float drawLanguageName(std::string_view name, float x, float y, float size, Color color, Align align)
{
    C2D_Font names = hasCjk(name) ? languageNamesFont() : nullptr;
    if (!names)
        return drawText(name, x, y, size, color, align);
    float width = 0;
    size_t i = 0;
    while (i < name.size())
        width += advance(names, namesScale, utf::decodeNext(name, i), size);
    // its baseline on the app font's
    drawLine(name, x, y + (baseline - namesBaseline) * size, size, color, align, names, width);
    return width;
}

float drawWrapped(std::string_view text, float x, float y, float width, float size, Color color, int maxLines,
                  Align align, float lineSpacing)
{
    const std::vector<std::string> lines = wrap(text, width, size, maxLines);
    const float step = lineHeight(size) * lineSpacing;
    float at = y;
    for (const std::string& line : lines)
    {
        const float lineX = align == Align::Center ? x + width / 2 : (align == Align::Right ? x + width : x);
        drawLine(line, lineX, at, size, color, align);
        at += step;
    }
    return at - y;
}

} // namespace tz::gfx
