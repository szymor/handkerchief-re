#!/bin/sh
# old_releases.sh VERSION < TAGS: the automatic releases besides VERSION, by their names (date and commit).
set -eu
grep -E '^[0-9]{4}\.[0-9]{2}\.[0-9]{2}-[0-9a-f]{7,}$' | grep -Fxv -- "$1" || true
