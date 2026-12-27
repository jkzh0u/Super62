#!/bin/sh
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Get the libraries TETRA receive on the RT-950 Pro is built with: libtetra
# and OpenACELP, at the commits west.yml has for the C62.
#
# Usage: scripts/rt950/fetch_tetra.sh DIR

set -e

DIR=$1
ROOT=$(cd "$(dirname "$0")/../.." && pwd)

mkdir -p "$DIR/config/tetra"

commit() {
    grep -A4 "name: $1\$" "$ROOT/west.yml" | sed -n 's/^ *revision: *//p' | head -1
}

fetch() { # name on GitHub, name in west.yml
    rev=$(commit "$2")
    [ -n "$rev" ] || { echo "$2: no revision in west.yml" >&2; exit 1; }
    rm -rf "${DIR:?}/$2"
    mkdir -p "$DIR/$2"
    curl -fsSL --retry 3 -o "$DIR/$2.tar.gz" \
        "https://codeload.github.com/sp5wwp/$1/tar.gz/$rev"
    tar -xzf "$DIR/$2.tar.gz" -C "$DIR/$2" --strip-components=1
    rm "$DIR/$2.tar.gz"
}

fetch libtetra libtetra
fetch OpenACELP openacelp

# As the C62's build sets them, without decryption and with shorter messages:
# RAM is what this radio is short of
sed -e 's/@TETRA_ENABLE_CRYPTO_VALUE@/0/' \
    -e 's/@TETRA_TMO_MAX_SDU_BITS@/1024/' \
    -e 's/@TETRA_DMO_MAX_SDU_BITS@/1024/' \
    -e 's/@TETRA_TMO_MAX_CALLS@/4/' \
    -e 's/@TETRA_SYNC_MAX_ERRORS@/4/' \
    -e 's/@TETRA_UPLINK_DETECT_VALUE@/0/' \
    -e 's/@TETRA_UPLINK_DECODE_VALUE@/0/' \
    "$DIR/libtetra/cmake/tetra_config.h.in" > "$DIR/config/tetra/tetra_config.h"

touch "$DIR/fetched"
