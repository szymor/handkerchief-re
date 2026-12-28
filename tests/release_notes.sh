#!/bin/sh
# release_notes.sh PACKAGE: what a release says, with the changes since the last one.
set -eu
last=$(git describe --tags --abbrev=0 --match 'v*' 2> /dev/null || true)
cat <<EOF
Built automatically from the newest state of \`master\`.

**The original game's files are not included.** You need your own copy of the English Windows
version. The README in the package says where to put it.

Unpack \`$1\` and start \`bin/hdk\`. It needs a 64-bit PC with Linux and SDL 3, on Debian 13
or a system at least as new.

## Changes${last:+ since $last}

EOF
if [ -n "$last" ]; then git log --no-merges --format='- %s' "$last..HEAD"; else git log --no-merges --format='- %s' -n 20; fi
