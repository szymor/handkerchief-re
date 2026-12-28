#!/usr/bin/env python3
"""Fails if any version of any file in the repository's history belongs to the original game.

Compares with docs/original-files.sha256, and refuses file names only the game has."""
import hashlib
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
EMPTY = hashlib.sha256(b"").hexdigest()  # the game has empty files, and so may we
NAMES = re.compile(r"\.(hdk|exe|dll|bmp|wav|avi|isu|sav|bin|obj|mkv|mp4)$", re.I)


def git(*args, **more):
    return subprocess.run(["git", "-C", str(ROOT), *args], check=True, stdout=subprocess.PIPE, **more).stdout


def main():
    if git("rev-parse", "--is-shallow-repository").strip() == b"true":
        sys.exit("no_game_data.py: needs the whole history")
    known = {}
    for line in (ROOT / "docs/original-files.sha256").read_text().splitlines():
        digest, name = line.split(None, 1)
        if digest != EMPTY:
            known[digest] = name
    if len(known) < 200:
        sys.exit("no_game_data.py: the list of the original's files is incomplete")
    objects = dict((l.split(" ", 1) + [""])[:2] for l in git("rev-list", "--objects", "--all", "HEAD").decode().splitlines())
    data = git("cat-file", "--batch", input="\n".join(objects).encode() + b"\n")
    at, bad, blobs = 0, [], 0
    while at < len(data):
        end = data.index(b"\n", at)
        name, kind, size = data[at:end].decode().split()
        body = data[end + 1 : end + 1 + int(size)]
        at = end + 2 + int(size)
        if kind != "blob":
            continue
        blobs += 1
        path = objects[name]
        same = known.get(hashlib.sha256(body).hexdigest())
        if same:
            bad.append(f"{path} ({name[:8]}) is the original's {same}")
        elif NAMES.search(path):
            bad.append(f"{path} ({name[:8]}): files of this kind do not belong here")
    print("\n".join(bad) or f"no game data among {blobs} files")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
