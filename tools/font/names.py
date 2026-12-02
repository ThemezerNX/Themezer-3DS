#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Themezer-3DS contributors
"""Helpers of tools/font/build.sh.

    names.py letters <language.cpp> <lang dir>
                                       the code points of the CJK and Latin-1 letters of the language names, and of the letters and
                                       quotes of the languages the console hasn't got that its languages don't use,
                                       for mkbcfnt -w
    names.py trim <in.bcfnt> <out>     cuts the glyph sheet to the rows the glyphs use: mkbcfnt makes it 1024x1024
                                       (512 KB) for any number of glyphs
"""

import json
import pathlib
import re
import struct
import sys

# gfx/text.cpp draws a name with this font when it has a letter from here on: CJK and Hangul
FIRST_CJK = 0x2E80
# the translations of the languages the console has, whose letters its font has: the font's of their regions
CONSOLE = ["de", "es", "fr", "it", "nl", "pt", "ru"]
# the ones it hasn't (core/language's numbers from 16)
OTHERS = ["pl", "tr", "uk"]


def texts(path):
    """The English keys and the translations of a romfs/lang file, as one string."""
    out = []
    for key, value in json.load(open(path, encoding="utf-8")).items():
        out += [key] + (value if isinstance(value, list) else [value])
    return "".join(out)


def letters(path, lang):
    text = open(path, encoding="utf-8").read()
    names = re.findall(r'\{\d+, "[^"]+", "([^"]+)"\}', text)
    found = {ord(c) for name in names for c in name if ord(c) >= FIRST_CJK}
    if not found:
        sys.exit(f"{path}: no CJK language names")
    lang = pathlib.Path(lang)
    known = set("".join(texts(lang / f"{code}.json") for code in CONSOLE))
    new = "".join(names) + "".join(texts(lang / f"{code}.json") for code in OTHERS)
    # the Russian alphabet is in every console's font, also the capitals its texts happen not to use
    # the names' Latin-1 letters (ñ, ç, ê, ü), which a Chinese, Korean or Taiwanese console's font may not have
    found |= {ord(c) for name in names for c in name if 0x80 <= ord(c) < 0x100}
    found |= {ord(c) for c in new if c not in known and ord(c) >= 0x100 and not "А" <= c <= "я"}
    # first, so glyph 0, which mkbcfnt makes the font's stand-in for a missing letter: never one gfx/text.cpp asks for
    found.add(ord("?"))
    print(" ".join(str(c) for c in sorted(found)))


def trim(source, target):
    data = bytearray(open(source, "rb").read())
    if data[:4] != b"CFNT" or data.count(b"TGLP") != 1:
        sys.exit(f"{source} isn't a font of mkbcfnt's")
    header_size = struct.unpack_from("<H", data, 6)[0]
    finf = header_size  # FINF follows the header
    tglp = struct.unpack_from("<I", data, finf + 16)[0] - 8
    cell_w, cell_h = data[tglp + 8], data[tglp + 9]
    sheet_size, sheets, fmt, per_row, per_column, width, height, sheet_at = struct.unpack_from(
        "<IHHHHHHI", data, tglp + 12)
    glyphs = 0
    cwdh = struct.unpack_from("<I", data, finf + 20)[0] - 8
    while cwdh >= 0:
        first, last, following = struct.unpack_from("<HHI", data, cwdh + 8)
        glyphs = max(glyphs, last + 1)
        cwdh = following - 8 if following else -1
    if sheets != 1 or fmt != 11 or glyphs > per_row * per_column:
        sys.exit(f"{source}: expected one A4 sheet, has {sheets} of format {fmt}")
    rows = -(-glyphs // per_row)
    new_height = 8
    while new_height < rows * (cell_h + 1):
        new_height *= 2
    # the sheet is in 8x8 tiles, row by row of tiles: the first rows are the start of the data
    new_size = width * new_height // 2
    end = sheet_at + sheet_size
    removed = sheet_size - new_size
    out = data[: sheet_at + new_size] + data[end:]
    struct.pack_into("<I", out, tglp + 12, new_size)
    struct.pack_into("<H", out, tglp + 26, new_height)

    def moved(at):  # a pointer into the file (8 bytes into its section) past the sheet
        value = struct.unpack_from("<I", out, at)[0]
        if value >= end:
            struct.pack_into("<I", out, at, value - removed)

    moved(finf + 20)  # CWDH
    moved(finf + 24)  # CMAP
    for section, next_at in ((b"CWDH", 12), (b"CMAP", 16)):
        at = out.find(section, sheet_at + new_size)
        while at >= 0:
            moved(at + next_at)
            at = out.find(section, at + 4)
    struct.pack_into("<I", out, 12, len(out))
    open(target, "wb").write(out)
    print(f"{target}: {glyphs} glyphs, sheet {width}x{new_height}, {len(out)} bytes")


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "letters":
        letters(sys.argv[2], sys.argv[3])
    elif len(sys.argv) == 4 and sys.argv[1] == "trim":
        trim(sys.argv[2], sys.argv[3])
    else:
        sys.exit(__doc__)
