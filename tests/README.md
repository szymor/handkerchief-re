# Tests

    tests/run.py

builds the port and runs everything. Exit code 0 means that all tests passed. `--help` lists the
options; `tests/run.py k3 menus` runs only the tests whose names start with these words.

Most tests need the original game, which is not in this repository. They look for it in `--data`,
`HDK_DATA`, `Handkerchief FULL/HDKWIN` here and `~/.local/share/handkerchief/HDKWIN`. They only read
from there; `run.py` fails if a file in that folder has changed.

## Comparisons with the original

A recording holds the state of the running original after every tick: characters, shots, items,
camera and random numbers. The port gets the same keys and must reach the same state. All recordings
and the result each must give are in [recordings.txt](recordings.txt); the keys are in `keys/`.

**The recordings are not in this repository**, because they are copies of the original's memory.
They belong in `work/recordings`, or in the folder named by `--recordings`. A missing one counts as
not passed. Keep a copy of that folder: some old ones cannot be made again from the table.

| To do | Command |
|---|---|
| See where a comparison differs | `tests/run.py --show k3` |
| Make a recording again | `tests/run.py --record vm0` (needs Wine, Xvfb and MinGW) |
| Add one | Add its line without a result, its keys as `keys/NAME.txt`, record it, then `--accept` |
| Take new results as right | `tests/run.py --accept NAME`, after a deliberate change |

A new line has no result yet, so the recorder needs `TICKS=n` in it.

## Tests of the port alone

| Names | What they do |
|---|---|
| `menus`, `keyscreen`, `gamepad`, `pause` | Go through the windows and check what each key does |
| `snap`, `rides` | Save during random play, load, and go on with both games; they must stay the same |
| `roam`, `loops` | Random play in every level; checks the squads, and that no gun keeps sounding |
| `exits`, `ending` | Every exit of every level, and the end of the game |
| `damaged` | Damaged saved games must be refused, not crash |

`tests/run.py --sanitize` runs all of it with checks of memory use.

## Without the original

These run for every push, see [build.yml](../.github/workflows/build.yml):

- `no_game_data.py`: no file of the original is in the repository or its history
- `package.sh`: the package holds only our files, and the program starts
