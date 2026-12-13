// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Themezer-3DS contributors

#include "domain/splashes.hpp"

#include "core/path.hpp"
#include "core/zip.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tz::splashes
{

namespace
{

std::optional<Fingerprint> fingerprintOf(FileSystem& sd, const char* path)
{
    auto data = sd.readFile(path, kMaxSize);
    if (!data || data->empty())
        return std::nullopt;
    return Fingerprint{static_cast<uint32_t>(data->size()), crc32(*data)};
}

Expected<void> replace(FileSystem& sd, const char* path, ByteSpan data)
{
    if (data.size() > kMaxSize)
        return fail(Errc::TooLarge, std::string(path) + " too large");
    return sd.writeFile(path, data);
}

Expected<void> removeIfThere(FileSystem& sd, const char* path)
{
    auto removed = sd.removeFile(path);
    if (!removed && removed.error().code != Errc::NotFound)
        return removed;
    return {};
}

// Written beside the old file first: Luma3DS goes back to its defaults for all its settings when its configuration
// doesn't read.
Expected<void> replaceConfig(FileSystem& sd, const char* path, ByteSpan data)
{
    const std::string part = std::string(path) + ".part";
    TZ_CHECK(sd.writeFile(part, data));
    TZ_CHECK(sd.removeFile(path));
    return sd.rename(part, path);
}

// v11 and later read an INI file at boot, and any line it doesn't understand resets it, so only the one line changes.
struct IniSplashLine
{
    size_t start = 0;
    size_t end = 0; // without its "\r"
    bool off = false;
};

std::optional<IniSplashLine> splashLineInIni(const std::string& text)
{
    constexpr std::string_view kKey = "splash_position=";
    for (size_t start = 0; start < text.size();)
    {
        const size_t end = std::min(text.find('\n', start), text.size());
        std::string line = text.substr(start, end - start);
        std::erase_if(line, [](char c) { return c == ' ' || c == '\t' || c == '\r'; });
        if (line.size() >= kKey.size() && path::equalsIgnoreCase(std::string_view(line).substr(0, kKey.size()), kKey))
            return IniSplashLine{start, end - (text[end - 1] == '\r' ? 1 : 0),
                                 path::equalsIgnoreCase(std::string_view(line).substr(kKey.size()), "off")};
        start = end + 1;
    }
    return std::nullopt;
}

std::optional<std::string> readIni(FileSystem& sd)
{
    auto config = sd.readFile(kLumaIniPath, 0x4000);
    if (!config)
        return std::nullopt;
    return std::string(config->begin(), config->end());
}

Expected<bool> turnOnInIni(FileSystem& sd)
{
    std::optional<std::string> text = readIni(sd);
    if (!text)
        return false;
    const auto line = splashLineInIni(*text);
    if (!line || !line->off)
        return false;
    text->replace(line->start, line->end - line->start, "splash_position = before payloads");
    const ByteSpan data(reinterpret_cast<const uint8_t*>(text->data()), text->size());
    TZ_CHECK(replaceConfig(sd, kLumaIniPath, data));
    return true;
}

// v8.1 to v10.3: "CONF", the format version (2.x), then the options as bits. The multi-choice options take two bits
// each in the word at 0xC; the splash is the third of them (off, before payloads, after payloads). Older versions
// pack them elsewhere and are left alone. The configuration when it has splashes off.
std::optional<Bytes> offBin(FileSystem& sd)
{
    auto config = sd.readFile(kLumaBinPath, 0x1000);
    if (!config || config->size() < 0x10 || !startsWith(*config, "CONF") || readU16(*config, 4) != 2)
        return std::nullopt;
    if (((readU32(*config, 0xC) >> 4) & 3) != 0)
        return std::nullopt;
    return std::move(*config);
}

Expected<bool> turnOnInBin(FileSystem& sd)
{
    std::optional<Bytes> config = offBin(sd);
    if (!config)
        return false;
    writeU32(config->data() + 0xC, readU32(*config, 0xC) | 1u << 4);
    TZ_CHECK(replaceConfig(sd, kLumaBinPath, *config));
    return true;
}

} // namespace

Expected<Current> readCurrent(FileSystem& sd)
{
    return Current{fingerprintOf(sd, kTopPath), fingerprintOf(sd, kBottomPath)};
}

Expected<void> install(FileSystem& sd, ByteSpan top, ByteSpan bottom, Screens screens)
{
    const bool wantTop = screens != Screens::Bottom;
    const bool wantBottom = screens != Screens::Top;
    if ((!wantTop || top.empty()) && (!wantBottom || bottom.empty()))
        return fail(Errc::NotFound, "no splash for these screens");

    TZ_CHECK(sd.createDirectories("/luma"));
    if (wantTop)
    {
        if (!top.empty())
            TZ_CHECK(replace(sd, kTopPath, top));
        else if (screens == Screens::Both)
            TZ_CHECK(removeIfThere(sd, kTopPath));
    }
    if (wantBottom)
    {
        if (!bottom.empty())
            TZ_CHECK(replace(sd, kBottomPath, bottom));
        else if (screens == Screens::Both)
            TZ_CHECK(removeIfThere(sd, kBottomPath));
    }
    return {};
}

Expected<void> uninstall(FileSystem& sd)
{
    TZ_CHECK(removeIfThere(sd, kTopPath));
    return removeIfThere(sd, kBottomPath);
}

Expected<Files> readInstalled(FileSystem& sd)
{
    Files files;
    if (auto top = sd.readFile(kTopPath, kMaxSize))
        files.top = std::move(*top);
    if (auto bottom = sd.readFile(kBottomPath, kMaxSize))
        files.bottom = std::move(*bottom);
    if (files.top.empty() && files.bottom.empty())
        return fail(Errc::NotFound, "no splash installed");
    return files;
}

bool isOffInLuma(FileSystem& sd)
{
    // v11 and later read only config.ini: a config.bin left from before doesn't count once it has the setting
    if (std::optional<std::string> text = readIni(sd))
        if (const auto line = splashLineInIni(*text))
            return line->off;
    return offBin(sd).has_value();
}

Expected<bool> turnOnInLuma(FileSystem& sd)
{
    // Both, should Luma3DS have been updated or downgraded since: it doesn't read the other one.
    const bool ini = TZ_TRY(turnOnInIni(sd));
    const bool bin = TZ_TRY(turnOnInBin(sd));
    return ini || bin;
}

std::optional<Image> toImage(ByteSpan data, bool top)
{
    const int width = top ? 400 : 320;
    const int height = 240;
    if (data.size() != static_cast<size_t>(width) * height * 3)
        return std::nullopt;

    // The screens' own layout: the picture turned a quarter, one column of 240 pixels at a time from the left,
    // each from the bottom up, in BGR.
    Image image(width, height);
    for (int x = 0; x < width; ++x)
    {
        for (int y = 0; y < height; ++y)
        {
            const uint8_t* source = data.data() + (static_cast<size_t>(x) * height + (height - 1 - y)) * 3;
            uint8_t* pixel = image.at(x, y);
            pixel[0] = source[2];
            pixel[1] = source[1];
            pixel[2] = source[0];
            pixel[3] = 0xFF;
        }
    }
    return image;
}

} // namespace tz::splashes
