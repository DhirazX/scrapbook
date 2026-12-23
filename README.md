# scrapbook

A small, offline journal and whiteboard for Linux, in a handwriting font.

- **Journal:** one page per day, with live Markdown formatting, a calendar and search.
- **Whiteboard:** pen, sketchy rectangles and arrows, text, on as many boards as you like.

Everything saves by itself, to plain files on your computer.

## Install or update

Needs Qt 6.11, CMake 3.24, Ninja and a C++20 compiler. On Fedora:

```
sudo dnf install cmake ninja-build gcc-c++ qt6-qtbase-devel qt6-qtdeclarative-devel
```

Close scrapbook, then, in this folder:

```
cmake --preset install && cmake --build --preset install && cmake --install build/install
```

This installs into `~/.local`. Open **scrapbook** from your app launcher.

## Uninstall

```
cmake --preset install && cmake --build --preset install --target uninstall
```

Your writing, boards and settings are left alone.

## From anywhere

```
scrapbook --board      # a blank whiteboard
scrapbook --journal    # today's page
```

Both work whether or not the app is already open. For a key in Hyprland:

```
bind = SUPER, W, exec, ~/.local/bin/scrapbook --board
```

Press **F1** in the app for all its keys.

## Where things are

| What | Where |
|---|---|
| Journal | `~/Scrapbook/journal/<date>/entry.md` |
| Whiteboards | `~/Scrapbook/boards/` |
| Older copies | `~/Scrapbook/.backups/` |
| Settings | `~/.config/scrapbook/settings.ini` |

Both folders can be changed under the gear. To back everything up, copy `~/Scrapbook`
(and any folder you chose yourself).

**Getting an older version back:** close the app, find the day or board in `.backups/`,
and copy the version you want over the current file. Trashed boards are in your
desktop's trash.

## Working on it

`SPEC.md` has the design. Development builds use `~/Scrapbook-dev`, never your real journal.

```
sudo dnf install libasan libubsan
cmake --preset debug && cmake --build --preset debug && ctest --test-dir build/debug
```

The font is [Excalifont](https://plus.excalidraw.com/excalifont), under the SIL Open Font License.
