#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Themezer-3DS contributors
#
# Rebuilds romfs/extra-letters.bcfnt: the letters of the language names in the settings (core/language.cpp) in Chinese,
# Japanese, Korean and Latin-1, and the Polish, Turkish and Ukrainian ones the console's languages don't use, from Noto,
# as a console's font may not have them (gfx/text.cpp uses this font for a letter its font hasn't got).
#
#     tools/font/build.sh
#
# Needs devkitPro's mkbcfnt and curl.

. "$(dirname "$0")/../lib.sh"

# Noto Sans CJK SC 2.004 (SIL Open Font License 1.1): it has the Japanese, Korean and Traditional letters too
URL=https://github.com/notofonts/noto-cjk/raw/Sans2.004/Sans/OTF/SimplifiedChinese/NotoSansCJKsc-Regular.otf
SHA256=2c76254f6fc379fddfce0a7e84fb5385bb135d3e399294f6eeb6680d0365b74b
# Noto Sans 2.015 (SIL Open Font License 1.1), for the Latin and Cyrillic letters, which Noto Sans CJK mostly hasn't got
LATIN_URL=https://github.com/notofonts/notofonts.github.io/raw/4272183ef30d39ced259afe9a8bc647ede14ceaf/fonts/NotoSans/hinted/ttf/NotoSans-Regular.ttf
LATIN_SHA256=478c558ea716033cd60c03438f628dfa75694dcf6b5f6d505a2f05fd2b4f3823
MKBCFNT=${DEVKITPRO:-/opt/devkitpro}/tools/bin/mkbcfnt

out=$WORK/font
mkdir -p "$out"
source=$out/NotoSansCJKsc-Regular.otf
if ! echo "$SHA256  $source" | shasum -a 256 -c - >/dev/null 2>&1; then
    curl -sSLf -o "$source" "$URL"
    echo "$SHA256  $source" | shasum -a 256 -c -
fi
latin=$out/NotoSans-Regular.ttf
if ! echo "$LATIN_SHA256  $latin" | shasum -a 256 -c - >/dev/null 2>&1; then
    curl -sSLf -o "$latin" "$LATIN_URL"
    echo "$LATIN_SHA256  $latin" | shasum -a 256 -c -
fi
"$PYTHON" "$TOOLS/font/names.py" letters "$ROOT/source/core/language.cpp" "$ROOT/romfs/lang" >"$out/letters.txt"
# size 15: cells 30 pixels high, as the console's font has them, which the app draws unscaled
"$MKBCFNT" -s 15 -w "$out/letters.txt" -o "$out/full.bcfnt" "$latin" "$source"
"$PYTHON" "$TOOLS/font/names.py" trim "$out/full.bcfnt" "$out/extra-letters.bcfnt"
install_asset "$out/extra-letters.bcfnt" romfs/extra-letters.bcfnt
