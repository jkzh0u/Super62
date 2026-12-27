#!/bin/sh
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Render the C62 main screen on the host with the firmware's own UI code,
# for a set of example states, to preview UI changes without a radio. See
# tests/platform/ui_render/ui_render.c.
#
# Usage: scripts/c62/ui_render.sh [-c channels.h] [-n MCC-MNC] [-t GSSI-ISSI]
#                                 [-s scale] [-r] [dir]
#
#   -r  as on the Radtel RT-950 Pro's 240 x 320 screen
#   -c  also draw memory mode for each channel of a C62_CHANNELS list, and
#       show the names of its TETRA_ID() entries
#   -n  network code shown for the example cell (default 235-78)
#   -t  called group and talker of the example calls (default 9001-320026)
#   -s  pixel scale of the PNG files (default 4)
#   dir output directory (default ui_render)
#
# Needs a C compiler and zlib.

set -e

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
CHANNELS=
RADIO=
TOOL_ARGS=

while getopts "c:n:rs:t:" opt; do
    case $opt in
        c) CHANNELS=$(cd "$(dirname "$OPTARG")" && pwd)/$(basename "$OPTARG") ;;
        n) TOOL_ARGS="$TOOL_ARGS -n $OPTARG" ;;
        r) RADIO="-DUI_RENDER_RT950 $ROOT/openrtx/src/core/graphics_scaled.c $ROOT/openrtx/src/ui/default/ui_tall.c" ;;
        s) TOOL_ARGS="$TOOL_ARGS -s $OPTARG" ;;
        t) TOOL_ARGS="$TOOL_ARGS -t $OPTARG" ;;
        *) sed -n '11,22p' "$0"; exit 2 ;;
    esac
done
shift $((OPTIND - 1))
OUT=${1:-ui_render}

BUILD=$(mktemp -d)
trap 'rm -rf "$BUILD"' EXIT

# The layout is a static function of ui.c, which needs most of the firmware:
# take just that function
awk '/^static void _ui_calculateLayout/,/^}/' \
    "$ROOT/openrtx/src/ui/default/ui.c" > "$BUILD/ui_layout.inc"
if [ ! -s "$BUILD/ui_layout.inc" ]; then
    echo "ui_calculateLayout not found in ui.c" >&2
    exit 1
fi

# The menu entries ui_menu.c draws are defined in ui.c too
awk '/^const char \*const menu_items\[\]/,/^const uint8_t author_num/' \
    "$ROOT/openrtx/src/ui/default/ui.c" > "$BUILD/ui_items.inc"
if [ ! -s "$BUILD/ui_items.inc" ]; then
    echo "menu entries not found in ui.c" >&2
    exit 1
fi

# The channel list editor's screens, on a list with keys and zones
python3 "$ROOT/scripts/chlist.py" "$ROOT/tests/unit/chlist_keys_list.h" \
    -o "$BUILD/che_render.bin" 2>/dev/null

# newlib's sniprintf() is the firmware's; the host has snprintf()
set -- -std=gnu17 -O1 -w -o "$BUILD/ui_render" \
    -DCONFIG_CHLIST \
    -DPLATFORM_LINUX -DFONT_UBUNTU_REGULAR -D_GNU_SOURCE \
    -Dsniprintf=snprintf -Dvsniprintf=vsnprintf \
    -DGIT_VERSION="\"$(git -C "$ROOT" describe --tags --always --dirty 2>/dev/null || echo unknown)\"" \
    -I"$ROOT/tests/platform/ui_render" -I"$BUILD" \
    -I"$ROOT/openrtx/include" -I"$ROOT/lib/QRCode/include" \
    -I"$ROOT/platform/targets/c62" \
    "$ROOT/tests/platform/ui_render/ui_render.c" \
    -DCHE_RENDER_IMAGE="\"$BUILD/che_render.bin\"" \
    "$ROOT/openrtx/src/core/chlist.c" \
    "$ROOT/openrtx/src/core/chlist_edit.c" \
    "$ROOT/openrtx/src/core/graphics.c" \
    "$ROOT/openrtx/src/core/utils.c" \
    "$ROOT/openrtx/src/core/tone_scan.c" \
    "$ROOT/openrtx/src/core/roger_beep.c" \
    "$ROOT/openrtx/src/core/startup_sound.c" \
    "$ROOT/openrtx/src/ui/default/ui_main.c" \
    "$ROOT/openrtx/src/ui/default/ui_menu.c" \
    "$ROOT/openrtx/src/ui/default/ui_modes.c" \
    "$ROOT/openrtx/src/ui/default/ui_small.c" \
    "$ROOT/openrtx/src/core/heard.c" \
    "$ROOT/openrtx/src/protocols/DMR/DmrStatus.c" \
    "$ROOT/openrtx/src/protocols/NXDN/NxdnStatus.c" \
    "$ROOT/openrtx/src/protocols/NXDN/NxdnTx.c" \
    "$ROOT/openrtx/src/protocols/NXDN/NxdnCoding.c" \
    "$ROOT/openrtx/src/protocols/DMR/DmrTx.c" \
    "$ROOT/openrtx/src/protocols/DMR/DmrFec.c" \
    "$ROOT/openrtx/src/protocols/DPMR/DpmrStatus.c" \
    "$ROOT/openrtx/src/protocols/DPMR/DpmrCoding.c" \
    "$ROOT/openrtx/src/protocols/DPMR/DpmrTx.c" \
    "$ROOT/openrtx/src/protocols/P25/P25Status.c" \
    "$ROOT/openrtx/src/protocols/DV/DvStatus.c" \
    "$ROOT/openrtx/src/ui/default/ui_strings.c" \
    "$ROOT/openrtx/src/protocols/TETRA/TetraIds.c" \
    "$ROOT/openrtx/src/protocols/TETRA/TetraCalls.c" \
    "$ROOT/openrtx/src/protocols/TETRA/TetraActivity.c" \
    "$ROOT/openrtx/src/protocols/TETRA/TetraHunt.c" \
    "$ROOT/lib/QRCode/qrcode.c"
if [ -n "$CHANNELS" ]; then
    set -- "$@" "-DCPS_BUILTIN_LIST=\"$CHANNELS\"" \
        "-DTETRA_ID_LIST=\"$CHANNELS\"" \
        "$ROOT/platform/drivers/CPS/cps_io_builtin.c"
else
    set -- "$@" "$ROOT/platform/drivers/stubs/cps_io_stub.c"
fi
# shellcheck disable=SC2086
cc "$@" $RADIO -lz -lm

mkdir -p "$OUT"
# shellcheck disable=SC2086
"$BUILD/ui_render" $TOOL_ARGS "$OUT"
