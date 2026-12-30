# scrapbook

A small, offline app for thinking on Linux, in a Nerd Font (or handwriting, or a serif).

![Typing notes, drawing next to them, and dragging words onto the whiteboard](docs/scrapbook.gif)

- **Pages:** notes on the left, a sketchy whiteboard on the right. Make one whenever you have something to work out.
- **Pictures:** paste or drop them onto the whiteboard, or press I to choose files.
- **Links:** type `[[` in the notes to link to another page; click a link to go there. Renaming pages never breaks them.
- **Journal:** one page per day, and a calendar.
- **Markdown, without the signs:** type `## ` and what follows is a heading; the signs only show where you edit them.
  Links to the web open with a click.
- **Your own files:** Ctrl+O, or `scrapbook notes.md`, edits a `.md` or `.txt` where it is. It can become a page any time.
- **Tasks:** `- [ ] milk` gets a box to tick with a click, or with Ctrl+Space.
- **Sidebar:** every page and the last few days, one click away. Ctrl+B opens and closes it; right-click a page to
  rename, pin, duplicate or throw it away.
- **From words to drawing:** select words in the notes and drag them onto the whiteboard.
- **Export:** Ctrl+E makes a PDF, picture, Markdown, plain text or SVG of the writing, the whiteboard or both.
- **Zoom:** Ctrl and + or - make the writing, or the whiteboard, larger or smaller.
- **Search:** Ctrl+F finds anything in either, from anywhere.

Everything saves by itself, to plain files on your computer.

| A page | The journal |
| --- | --- |
| ![Notes on the left, a whiteboard on the right](docs/page.png) | ![One day of the journal](docs/journal.png) |

![The same page in dark mode](docs/dark.png)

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

## With dnf

`packaging/scrapbook.spec` is the recipe for a Fedora package. `packaging/make_srpm.sh` packs it with the last
commit into a `.src.rpm`, which [COPR](https://copr.fedorainfracloud.org) turns into something `dnf` can install.

## With Nix

Try it without installing, or install it into your profile:

```
nix run github:DhirazX/scrapbook
nix profile install github:DhirazX/scrapbook
```

On NixOS, add `inputs.scrapbook.url = "github:DhirazX/scrapbook";` to your flake, and
`inputs.scrapbook.packages.${pkgs.stdenv.hostPlatform.system}.default` to `environment.systemPackages`.
While the repository is private, use `git+ssh://git@github.com/DhirazX/scrapbook` as the address instead.
`nix develop` has everything to work on it. All of this needs flakes turned on.

To download it ready-made instead of compiling it, run `cachix use dhirazx` first, and leave the flake's own
`nixpkgs` as it is (no `follows`).

## Uninstall

```
cmake --preset install && cmake --build --preset install --target uninstall
```

Your pages, journal and settings are left alone.

## From anywhere

```
scrapbook --new        # a blank page (--board does the same)
scrapbook --journal    # today's page
```

Both work whether or not the app is already open. For a key in Hyprland:

```
bind = SUPER, W, exec, ~/.local/bin/scrapbook --new
```

Press **F1** in the app for all its keys.

## Your own config

For more than the settings page offers, press **make a config file** at the bottom of it. That makes
`~/.config/scrapbook/config.toml`, with [everything you can set](assets/config/config.toml) listed in comments.

```toml
[writing]
font = "Iosevka"
size = 20

[colors.dark]
paper = "#1e1e2e"
accent = "#cba6f7"

[keys]
search = "Ctrl+P"
```

It is optional. What it says wins over the settings page, and shows as soon as you save it. The app never
changes it once it is made, so it can live in your dotfiles. Leave `settings.ini` out of those: that is the app's own memory.

With home-manager: `xdg.configFile."scrapbook/config.toml".source = ./scrapbook.toml;`

## Where things are

| What | Where |
|---|---|
| Journal | `~/Scrapbook/journal/<date>/entry.md` |
| Pages | `~/Scrapbook/boards/` |
| Older copies | `~/Scrapbook/.backups/` |
| Settings | `~/.config/scrapbook/settings.ini` |
| Your own config, if you made one | `~/.config/scrapbook/config.toml` |

Both folders can be changed in the settings, at the bottom of the sidebar. To back everything up, copy `~/Scrapbook`
(and any folder you chose yourself).

**Getting an older version back:** close the app, find the day or page in `.backups/`,
and copy the version you want over the current file. Trashed pages are in your
desktop's trash.

## Working on it

`SPEC.md` has the design. Development builds use `~/Scrapbook-dev`, never your real journal.

```
sudo dnf install libasan libubsan
cmake --preset debug && cmake --build --preset debug && ctest --test-dir build/debug
```

The fonts are [Excalifont](https://plus.excalidraw.com/excalifont),
[Liberation Serif](https://github.com/liberationfonts/liberation-fonts) and Fantasque Sans Mono from
[Nerd Fonts](https://github.com/ryanoasis/nerd-fonts), all under the SIL Open Font License.

## Licence

scrapbook is free software under the [GNU General Public License](LICENSE), version 3 or later.
[toml++](https://github.com/marzer/tomlplusplus), which reads the config file, is under the MIT licence.
