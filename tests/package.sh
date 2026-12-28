#!/bin/sh
# package.sh FILE.tar.gz: the package holds what it should and nothing else, and its program starts.
set -eu
dir=$(mktemp -d)
trap 'rm -r "$dir"' EXIT
tar -xzf "$1" -C "$dir" --strip-components=1

(cd "$dir" && find . -type f | sort) > "$dir.found"
sort > "$dir.wanted" <<'EOF'
./bin/hdk
./share/applications/handkerchief.desktop
./share/doc/handkerchief/README.md
./share/icons/hicolor/scalable/apps/handkerchief.svg
EOF
diff "$dir.wanted" "$dir.found" || { echo "package.sh: unexpected files in $1" >&2; exit 1; }
rm "$dir.wanted" "$dir.found"

"$dir/bin/hdk" --help > /dev/null
# Without the original's files it must say so and stop.
mkdir "$dir/empty"
if text=$(cd "$dir/empty" && env -u HDK_DATA HOME="$dir/empty" XDG_DATA_HOME= "$dir/bin/hdk" --headless --ticks 1 2>&1); then
    echo "package.sh: ran without the game" >&2; exit 1
fi
case $text in
    *"The original game was not found."*) echo "$1 is fine" ;;
    *) echo "package.sh: unexpected answer: $text" >&2; exit 1 ;;
esac
