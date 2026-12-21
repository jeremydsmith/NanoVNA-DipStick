#!/usr/bin/env bash
# JDS: build the interactive simulator (jds_live) from tools/sim. See JDS-SIM.md.
set -euo pipefail
cd "$(dirname "$0")"
gcc -O1 -g -w -DJDS_SIM_TRIMS -I../.. -I../../vna_modules $(sdl2-config --cflags) -o jds_live jds_live.c jds_sdcard.c \
    ../../vna_modules/dt_screens.c ../../vna_modules/dt_gfx.c ../../vna_modules/dt_fonts.c \
    $(sdl2-config --libs) -lm
echo "built tools/sim/jds_live"
