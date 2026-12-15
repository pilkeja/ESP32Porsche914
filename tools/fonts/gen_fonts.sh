#!/usr/bin/env bash
# Regenerates the Node B dash fonts in lib/p914_dash_ui/src/fonts/ from the
# Chakra Petch TTFs in this folder (SIL Open Font License, OFL-ChakraPetch.txt).
# Needs Node.js. Run from the repo root:  bash tools/fonts/gen_fonts.sh
#
# Big-digit fonts hold only digits and a few symbols, to save flash
# (docs/node_b_ui.md "Memory and drawing"). The 64 px font also has capital
# letters, for the alert takeover text.
set -euo pipefail
cd "$(dirname "$0")"
OUT=../../lib/p914_dash_ui/src/fonts
CONV="npx --yes lv_font_conv@1.5.3"
BOLD=ChakraPetch-Bold.ttf
SEMI=ChakraPetch-SemiBold.ttf
DIGITS=0x20,0x25,0x2D,0x2E,0x30-0x39

gen() {  # font range size name
  $CONV --font "$1" -r "$2" --size "$3" --bpp 4 --format lvgl --lv-include lvgl.h \
    --lv-font-name "$4" -o "$OUT/$4.c"
}

gen $BOLD $DIGITS 120 dash_digits_120
gen $BOLD 0x20-0x5A,0xB0 64 dash_digits_64
gen $BOLD $DIGITS 44 dash_digits_44
gen $SEMI 0x20-0x7E,0xB0 32 dash_text_32
gen $SEMI 0x20-0x7E,0xB0 24 dash_text_24
gen $SEMI 0x20-0x7E,0xB0 18 dash_text_18
