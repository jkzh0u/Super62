#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Get Codec2 (LGPL-2.1), M17's voice codec, at the commit
# subprojects/codec2.wrap has.
#
# Usage: scripts/rt950/fetch_codec2.sh DIR

set -e

DIR=$1
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
rev=$(sed -n 's/^ *revision *= *//p' "$ROOT/subprojects/codec2.wrap")
[ -n "$rev" ] || { echo "codec2.wrap: no revision" >&2; exit 1; }

rm -rf "${DIR:?}"
mkdir -p "$DIR"
curl -fsSL --retry 3 -o "$DIR.tar.gz" \
    "https://codeload.github.com/drowe67/codec2-dev/tar.gz/$rev"
tar -xzf "$DIR.tar.gz" -C "$DIR" --strip-components=1
rm "$DIR.tar.gz"
mkdir -p "$DIR/codec2"
cp "$ROOT/subprojects/packagefiles/codec2/codec2/version.h" "$DIR/codec2/"
cp "$ROOT/subprojects/packagefiles/codec2/codec2/version.h" "$DIR/src/"
touch "$DIR/fetched"
