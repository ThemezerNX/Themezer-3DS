#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Themezer-3DS contributors
#
# Rebuilds romfs/language-names.bcfnt: the letters of the Chinese, Japanese and Korean language names in the settings
# (core/language.cpp), from Noto Sans CJK, as a console of another region hasn't got them all in its font.
#
#     tools/font/build.sh
#
# Needs devkitPro's mkbcfnt and curl.

. "$(dirname "$0")/../lib.sh"

# Noto Sans CJK SC 2.004 (SIL Open Font License 1.1): it has the Japanese, Korean and Traditional letters too
URL=https://github.com/notofonts/noto-cjk/raw/Sans2.004/Sans/OTF/SimplifiedChinese/NotoSansCJKsc-Regular.otf
SHA256=2c76254f6fc379fddfce0a7e84fb5385bb135d3e399294f6eeb6680d0365b74b
MKBCFNT=${DEVKITPRO:-/opt/devkitpro}/tools/bin/mkbcfnt

out=$WORK/font
mkdir -p "$out"
source=$out/NotoSansCJKsc-Regular.otf
if ! echo "$SHA256  $source" | shasum -a 256 -c - >/dev/null 2>&1; then
    curl -sSLf -o "$source" "$URL"
    echo "$SHA256  $source" | shasum -a 256 -c -
fi
"$PYTHON" "$TOOLS/font/names.py" letters "$ROOT/source/core/language.cpp" >"$out/letters.txt"
# size 15: cells 30 pixels high, as the console's font has them, which the app draws unscaled
"$MKBCFNT" -s 15 -w "$out/letters.txt" -o "$out/full.bcfnt" "$source"
"$PYTHON" "$TOOLS/font/names.py" trim "$out/full.bcfnt" "$out/language-names.bcfnt"
install_asset "$out/language-names.bcfnt" romfs/language-names.bcfnt
