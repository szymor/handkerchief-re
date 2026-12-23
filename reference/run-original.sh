#!/bin/sh
# Run the original game from a scratch copy in its own Wine prefix, so neither
# your original files nor ~/.wine are touched.
set -eu
repo=$(cd "$(dirname "$0")/.." && pwd)
work=${HDK_WORK:-${XDG_CACHE_HOME:-$HOME/.cache}/handkerchief-original}
export WINEPREFIX="$work/prefix"
export WINEDLLOVERRIDES="mscoree,mshtml,winemenubuilder.exe="
[ -f "$repo/Handkerchief FULL/HDKWIN/HDKWIN.exe" ] || {
    echo "Put your copy of the game in: $repo/Handkerchief FULL" >&2; exit 1; }
mkdir -p "$work"
[ -d "$work/HDKWIN" ] || cp -r "$repo/Handkerchief FULL/HDKWIN" "$work/HDKWIN"
[ -d "$WINEPREFIX" ] || wineboot -i
cd "$work/HDKWIN"
exe=$(winepath -w "$work/HDKWIN/HDKWIN.exe")
exec wine explorer /desktop=handkerchief,1024x768 "$exe" "$@"
