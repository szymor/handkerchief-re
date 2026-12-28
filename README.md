# Handkerchief for Linux

A native Linux version of the action game *Handkerchief* (OPUS Corp., 1999). It is a new
program that reads the files of the original Windows game and plays like it.

**The game's own files are not included.** You need a copy of the English Windows version,
1.0.0.1. This project has no connection with OPUS Corp. or the owners of the name.

## Get it

Every change makes a new package under *Releases* on GitHub: unpack it and start `bin/hdk`. It
needs a 64-bit PC with SDL 3, on Debian 13 or a system at least as new. Or build it yourself:

## Build and install

You need a C++20 compiler, CMake 3.20 or later, and SDL 3.

| System | Packages |
|---|---|
| Arch | `sudo pacman -S --needed base-devel cmake sdl3` |
| Fedora | `sudo dnf install gcc-c++ cmake SDL3-devel` |
| Debian 13 and later | `sudo apt install g++ cmake libsdl3-dev` |

    cmake -S . -B build
    cmake --build build -j
    sudo cmake --install build        # or --prefix ~/.local, without sudo

`cpack --config build/CPackConfig.cmake` makes a `.tar.gz` of the program. It needs SDL 3 on
the system it runs on, and a system no older than the one it was made on.

## Add the game's files

Copy the game's folder with `HDKWIN.exe`, `Bitmap`, `System` and `Wav` to
`~/.local/share/handkerchief/HDKWIN`. Or leave it where it is and name it:

    hdk /path/to/HDKWIN

`HDK_DATA` can name the folder too. Capital letters in the file names do not matter. If
something is missing, or the version is another one, the program says so.

## Controls

| Action | Keyboard | Gamepad |
|---|---|---|
| Move | Arrow keys | Direction pad or left stick |
| Shoot, or throw a bomb | X | Left button |
| Jump | A or Up | Lower button |
| Crouch | S or Down | Right shoulder |
| Switch, turn, get in and out | Z | Upper button |
| Turncoat bomb, hold for a stronger one | C | Right button |
| Pause | F1 | Start |
| Save | F2 | Left shoulder |
| Choose keys | F3 | Controls, in the title menu |
| Stop the game | F4 | Back |

Every action can get another key or button in the Controls window. Menus always work with the
arrow keys, Enter and Escape. F11 or Alt+Enter switches full screen, F10 the scaling.

F2 saves only while somebody follows you, and costs you all followers. Save boxes keep them.

## Saved games

Saved games and chosen keys are in `~/.local/share/handkerchief`. Games saved by the original
are not offered.

`hdk --help` lists all options.

## More

- [docs/porting-plan.md](docs/porting-plan.md): what is done and what is left
- [docs/findings.md](docs/findings.md): how the original works
- [tests/README.md](tests/README.md): how the program is tested

No licence has been chosen for this program yet.
