"""Records the original game for run.py --record. It runs in Wine on a screen of its own,
from a copy in work/record, so neither the original files nor ~/.wine are touched."""
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WORK = ROOT / "work/record"

# What the settings in recordings.txt are called in tools/oracle/oracle.c.
NAMES = {"LEVEL": "HDK_LEVEL", "AT": "HDK_PLACE", "AT2": "HDK_PLACE2", "SAFE": "HDK_SAFE", "KEY": "HDK_KEY", "BEAT": "HDK_BEAT",
         "HURT": "HDK_HURT", "PAY": "HDK_MONEY", "RAIN": "HDK_RAIN", "WOUND": "HDK_WOUND", "SHIELD": "HDK_SHIELD", "MASTER": "HDK_MASTER"}
SECONDS_PER_TICK = 0.1


def prepare(data):
    for tool in ("wine", "Xvfb", "i686-w64-mingw32-gcc"):
        if not shutil.which(tool):
            sys.exit(f"run.py: recording needs {tool}")
    WORK.mkdir(parents=True, exist_ok=True)
    if not (WORK / "HDKWIN").exists():
        shutil.copytree(data, WORK / "HDKWIN")
    for command in (["-shared", "-o", "oracle.dll", "oracle.c"], ["-o", "launch.exe", "launch.c"]):
        source = ROOT / "tools/oracle" / command[-1]
        subprocess.run(["i686-w64-mingw32-gcc", "-O2", "-w", *command[:-2], str(WORK / "HDKWIN" / command[-2]), str(source)], check=True)


def ticks_of(row):
    """As many as the comparison had, and one."""
    if "TICKS" in row.settings:
        return int(row.settings["TICKS"])
    words = row.expected.split()
    return int(words[0]) + 1 if len(words) > 1 and words[1].startswith("ticks") else 0


def record_one(row, recordings, display):
    ticks = ticks_of(row)
    if row.program not in ("scene", "demo") or not ticks or "SAVE" in row.settings or not {"LEVEL"} & set(row.settings) and row.program == "scene":
        print(f"{row.name}: how it was recorded is not in the table")
        return False
    keys = ROOT / "tests/keys" / f"{row.file}.txt"
    log = recordings / f"{row.file}.bin"
    env = {k: v for k, v in os.environ.items() if not k.startswith("HDK_") and k != "WAYLAND_DISPLAY"}
    env.update(DISPLAY=display, WINEPREFIX=str(WORK / "prefix"), WINEDLLOVERRIDES="mscoree,mshtml,winemenubuilder.exe=", WINEDEBUG="-all",
               HDK_TICKS=str(ticks), HDK_LOG=f"Z:{log}", HDK_NO_TITLE="1")
    if keys.exists():
        env["HDK_SCRIPT"] = f"Z:{keys}"
    if row.program == "demo":
        env.update(HDK_TITLE="1", HDK_RANDOM=row.arguments[0])
    env.update({NAMES[k]: v for k, v in row.settings.items() if k in NAMES})
    if not (WORK / "prefix").exists():
        subprocess.run(["wineboot", "-i"], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    start = time.time()
    command = ["wine", "explorer", "/desktop=record,1024x768", f"Z:{WORK}/HDKWIN/launch.exe", "HDKWIN.exe", "oracle.dll"]
    try:
        subprocess.run(command, cwd=WORK / "HDKWIN", env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=40 + ticks * SECONDS_PER_TICK)
    except subprocess.TimeoutExpired:
        pass
    subprocess.run(["wineserver", "-k"], env=env)
    made = log.is_file() and log.stat().st_mtime > start - 1
    print(f"{row.name}: {'recorded' if made else 'FAILED'}, {time.time() - start:.0f} s")
    return made


def record(table, data, recordings):
    prepare(data)
    recordings.mkdir(parents=True, exist_ok=True)
    read, write = os.pipe()
    screen = subprocess.Popen(["Xvfb", "-displayfd", str(write), "-screen", "0", "1024x768x24", "-nolisten", "tcp"], pass_fds=[write],
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    os.close(write)
    try:
        display = ":" + os.fdopen(read).readline().strip()
        good = [record_one(row, recordings, display) for row in table]
    finally:
        screen.terminate()
    return 0 if all(good) else 1
