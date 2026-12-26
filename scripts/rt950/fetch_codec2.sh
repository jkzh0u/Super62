#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Get Codec2, M17's speech, for the RT-950 Pro: the commit and the added
# files that subprojects/codec2.wrap has for the other radios.
#
# Usage: scripts/rt950/fetch_codec2.sh DIR

set -e

DIR=$1
ROOT=$(cd "$(dirname "$0")/../.." && pwd)

rev=$(sed -n 's/^revision *= *//p' "$ROOT/subprojects/codec2.wrap")
[ -n "$rev" ] || { echo "codec2: no revision in codec2.wrap" >&2; exit 1; }

rm -rf "${DIR:?}"
mkdir -p "$DIR"
curl -fsSL --retry 3 -o "$DIR/codec2.tar.gz" \
    "https://codeload.github.com/drowe67/codec2-dev/tar.gz/$rev"
tar -xzf "$DIR/codec2.tar.gz" -C "$DIR" --strip-components=1
rm "$DIR/codec2.tar.gz"
cp -r "$ROOT/subprojects/packagefiles/codec2/." "$DIR/"

touch "$DIR/fetched"
