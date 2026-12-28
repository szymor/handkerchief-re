#!/usr/bin/env python3
"""Builds the port and its test programs and runs every test. See README.md in this folder.

  tests/run.py                 everything
  tests/run.py k3 vm menus     only the tests whose names start so
  tests/run.py --list          the names
  tests/run.py --show k3       a recording's comparison with the first differing ticks
  tests/run.py --sanitize      with checks of memory use (slow; a few at a time)
  tests/run.py --accept        take the results as the right ones, after a deliberate change
  tests/run.py --record vm0    record the original again (needs Wine, Xvfb and MinGW)
"""
import argparse
import concurrent.futures
import os
import re
import shlex
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TABLE = ROOT / "tests/recordings.txt"
KEYS = ROOT / "tests/keys"
SETTING = re.compile(r"[A-Z][A-Z0-9_]*=")
TIMEOUT = 300

# Tests that need no recording: name, program, arguments, what the output must contain.
# {data} is the game's folder, {out} a new empty one.
PLAY = [
    ("data", "hdkcheck", "{data}", r""),
    ("pictures", "hdkview", "{data} --check", r""),
    ("menus", "test_menus", "{out}/saves {out}", r"^wrong 0$"),
    ("keyscreen", "test_keyscreen", "{out}", r"^wrong 0$"),
    ("gamepad", "test_padtest", "{out}", r"^wrong 0$"),
    ("pause", "test_pause", "", r""),
    ("pauseloops", "test_pauseloops", "", r"^wrong 0$"),
    ("exits", "test_exits", "{data}", r"^exits ok [1-9]\d+, arrival missing 0$"),
    ("ending", "test_ending", "12000 {out} 2100", r"^t\d+ over$"),
    ("damaged", "test_fuzz", "15 1 {out} {data}/User/User01.HDK", r""),
    *[(f"snap{i}", "test_snap", f"{i} 6 160", r": [1-9]\d* saves .*, wrong 0$") for i in range(6)],
    *[(f"roam{i}", "test_roam", f"{i} 8 150", r"squad ticks [1-9].*, wrong 0$") for i in range(8)],
    *[(f"rides{i}", "test_rides", f"{i} 24 90", r": [1-9]\d* saves .*, wrong 0$") for i in range(24)],
    *[(f"loops{i}", "test_loops", f"{i} 8 150", r", stuck 0$") for i in range(8)],
]


class Row:
    """A line of recordings.txt."""

    def __init__(self, line):
        self.line = line
        call, _, self.expected = (p.strip() for p in line.partition("=>"))
        self.call = call
        self.name, self.program, *rest = shlex.split(call)
        self.file = self.name.split(":")[0]
        self.settings = dict(w.split("=", 1) for w in rest if SETTING.match(w))
        self.arguments = [w for w in rest if not SETTING.match(w)]


def rows():
    return [Row(l) for l in TABLE.read_text().splitlines() if l.strip() and not l.startswith("#")]


def find_game(given):
    places = [given, os.environ.get("HDK_DATA"), ROOT / "Handkerchief FULL/HDKWIN", Path.home() / ".local/share/handkerchief/HDKWIN"]
    for p in places:
        if p and (Path(p) / "HDKWIN.exe").is_file():
            return Path(p).resolve()
    sys.exit("run.py: the original game was not found; name its folder with --data")


def find_recordings(given):
    return Path(given or os.environ.get("HDK_RECORDINGS") or ROOT / "work/recordings").resolve()


def build(sanitize, jobs):
    folder = ROOT / ("build-sanitize" if sanitize else "build-tests")
    configure = ["cmake", "-S", str(ROOT), "-B", str(folder), "-DHDK_TESTS=ON", f"-DHDK_SANITIZE={'ON' if sanitize else 'OFF'}"]
    for step in (configure, ["cmake", "--build", str(folder), "-j", str(jobs)]):
        done = subprocess.run(step, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if done.returncode:
            sys.exit(done.stdout[-4000:] + "\nrun.py: the build failed")
    return folder


def program(folder, name):
    for p in (folder / "tests" / name, folder / name):
        if p.is_file():
            return str(p)
    sys.exit(f"run.py: {name} was not built")


def run(command, data, settings=None):
    env = {k: os.environ[k] for k in ("PATH", "HOME", "LANG", "TMPDIR") if k in os.environ}
    env.update(HDK_DATA=str(data), SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy", UBSAN_OPTIONS="halt_on_error=1", **(settings or {}))
    try:
        done = subprocess.run(command, cwd=ROOT, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=TIMEOUT)
    except subprocess.TimeoutExpired:
        return None, f"stopped after {TIMEOUT} seconds"
    return done.returncode, done.stdout.decode(errors="replace")


def comparison(row, folder, data, recordings, lines=0):
    """The command and the settings for one row."""
    settings = dict(row.settings, N=str(lines))
    if "SAVE" in settings:
        inside = data if settings["SAVE"].startswith("User/") else recordings
        settings["SAVE"] = str(inside / settings["SAVE"])
    log = str(recordings / f"{row.file}.bin")
    if row.program == "hdk":
        command = [program(folder, "hdk"), str(data), *row.arguments]
    elif row.program == "trace":
        command = [program(folder, "hdktrace"), str(data), row.arguments[0], log, *row.arguments[1:]]
    elif row.program == "whole":
        command = [program(folder, "test_whole"), str(data), log, *row.arguments]
    else:
        command = [program(folder, f"test_{row.program}"), log, *row.arguments]
    return command, settings


def summary(row, text):
    lines = [l.strip() for l in text.splitlines() if l.strip()]
    if row.program == "trace":
        lines = [l for l in lines[-2:] if " differ" in l]
    elif row.program == "hdk":
        lines = lines[-1:]
    else:
        lines = [l.split(".bin: ", 1)[1] for l in lines if ".bin: " in l][-1:]
    return re.sub(r"\s+", " ", " / ".join(lines)).strip().rstrip(";")


def test_recording(row, folder, data, recordings):
    if row.program != "hdk" and not (recordings / f"{row.file}.bin").is_file():
        return "missing", "", ""
    code, text = run(*(lambda c: (c[0], data, c[1]))(comparison(row, folder, data, recordings)))
    got = summary(row, text)
    if code not in ((0, 1) if row.program == "trace" else (0,)) or not got:  # hdktrace: 1 if anything differs
        return "failed", f"exit code {code}", text[-1500:]
    return ("ok", got, "") if got == row.expected else ("failed", got, f"  expected {row.expected or 'nothing yet'}\n  got      {got}")


def test_play(entry, folder, data):
    name, prog, arguments, wanted = entry
    with tempfile.TemporaryDirectory(prefix="hdktest-") as out:
        command = [program(folder, prog)] + [a.format(data=data, out=out) for a in arguments.split()]
        code, text = run(command, data)
    good = code == 0 and re.search(wanted, text, re.M)
    last = text.strip().splitlines()[-1] if text.strip() else ""
    return ("ok", last, "") if good else ("failed", last, f"  exit code {code}\n{text[-1500:]}")


def snapshot(folder):
    return {str(p.relative_to(folder)): (p.stat().st_size, p.stat().st_mtime_ns) for p in folder.rglob("*") if p.is_file()}


def accept(results):
    text = TABLE.read_text().splitlines()
    for i, line in enumerate(text):
        if line.strip() and not line.startswith("#"):
            row = Row(line)
            if row.name in results:
                text[i] = f"{row.call} => {results[row.name]}"
    TABLE.write_text("\n".join(text) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("names", nargs="*", help="only tests whose names start like this")
    parser.add_argument("--data", help="folder of the original game")
    parser.add_argument("--recordings", help="folder of the recordings (work/recordings)")
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--show", action="store_true")
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--accept", action="store_true")
    parser.add_argument("--record", action="store_true")
    parser.add_argument("-j", "--jobs", type=int, help="tests at a time")
    args = parser.parse_args()

    chosen = lambda name: not args.names or any(name.startswith(n) for n in args.names)
    table = [r for r in rows() if chosen(r.name)]
    play = [p for p in PLAY if chosen(p[0])]
    if not table and not play:
        sys.exit("run.py: no test has such a name")
    if args.list:
        print("\n".join([r.name for r in table] + [p[0] for p in play]))
        return
    data, recordings = find_game(args.data), find_recordings(args.recordings)
    if args.record:
        from record import record
        if not args.names:
            sys.exit("run.py: name the recordings to make")
        sys.exit(record(table, data, recordings))

    jobs = args.jobs or min(os.cpu_count() or 1, 2 if args.sanitize else 6)
    before = snapshot(data)
    folder = build(args.sanitize, min(os.cpu_count() or 1, 2 if args.sanitize else 4))
    if args.show:
        for row in table:
            command, settings = comparison(row, folder, data, recordings, 12)
            print(f"== {row.name}\n{run(command, data, settings)[1]}")
        return

    start, results, failed, missing = time.time(), {}, [], []
    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        work = {pool.submit(test_play, p, folder, data): p[0] for p in play}
        work.update({pool.submit(test_recording, r, folder, data, recordings): r.name for r in table})
        for done in concurrent.futures.as_completed(work):
            name = work[done]
            state, result, details = done.result()
            if state == "missing":
                missing.append(name)
                continue
            if state == "failed":
                if args.accept and details.startswith("  expected"):
                    print(f"accepted {name}: {result}")
                else:
                    failed.append(name)
                    print(f"FAILED {name}\n{details}", flush=True)
            results[name] = result
    if args.accept:
        accept({r.name: results[r.name] for r in table if r.name in results and r.name not in failed})
    if snapshot(data) != before:
        failed.append("the original game's files were changed")
        print(f"FAILED: a test changed files in {data}")
    if missing:
        print(f"not run, no recording in {recordings}: {' '.join(sorted(missing))}")
    print(f"{len(results) - len([f for f in failed if f in results])} passed, {len(failed)} failed, {len(missing)} without a recording, {time.time() - start:.0f} s")
    sys.exit(1 if failed or missing else 0)


if __name__ == "__main__":
    main()
