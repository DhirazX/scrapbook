# scrapbook

**A notebook for your computer: write on the left, draw on the right.** There is also a journal with one page for every
day. It works without the internet or an account, and everything stays on your computer as ordinary files.

![Typing notes, drawing next to them, and dragging words onto the whiteboard](docs/scrapbook.gif)

| A page | The journal |
| --- | --- |
| ![Notes on the left, a whiteboard on the right](docs/page.png) | ![One day of the journal](docs/journal.png) |

![The same page in dark mode](docs/dark.png)

**On this page:** [Install](#install) · [Your first page](#your-first-page) · [What it can do](#what-it-can-do) ·
[Keys](#keys-worth-knowing) · [Where your notes are](#where-your-notes-are) · [Make it yours](#make-it-yours) ·
[For developers](#for-developers)

## Install

scrapbook runs on Windows, Mac and Linux. Pick the one that fits you.

### Windows 10 and 11

1. Download `scrapbook-0.1.0-setup.exe` from the [releases](https://github.com/DhirazX/scrapbook/releases).
2. Open it. Windows may say it does not know who made this, because the app is not signed: choose **More info**, then
   **Run anyway**.
3. Open **scrapbook** from the Start menu.

No administrator password is needed. If you would rather not install anything, download the `.zip` instead, unpack it and
open `scrapbook.exe` inside.

To update, run the newer setup over it. To remove it, use **Installed apps** in the Windows settings. Your pages stay
either way.

### Mac

For macOS 13 (Ventura) or newer, on both Apple and Intel Macs.

1. Download `scrapbook-0.1.0-macos.dmg` from the [releases](https://github.com/DhirazX/scrapbook/releases) and open it.
2. Drag **scrapbook** onto the **Applications** folder beside it.
3. Open **scrapbook** from Applications. The first time, macOS says that it could not check the app, because it is not
   registered with Apple. Click **Done**, not "Move to Bin".
4. Open **System Settings → Privacy & Security**, scroll down to **Security** and click **Open Anyway** next to
   scrapbook. The button is there for about an hour after you tried to open it. Confirm with your password.

From then on it opens like any other app.

To **update**, close scrapbook and drag the newer one onto Applications in the same way, choosing **Replace**. macOS will
ask about it once more. To **remove** it, drag scrapbook from Applications to the Bin. Your pages stay either way: they are
in the `Scrapbook` folder in your home folder.

### Fedora 44

There is no ready-made package yet, so your computer builds the app itself. That takes a few minutes. Open a
terminal and paste these one at a time:

1. Get the tools it needs:

   ```
   sudo dnf install git cmake ninja-build gcc-c++ qt6-qtbase-devel qt6-qtdeclarative-devel qt6-qtsvg
   ```

2. Download scrapbook and go into its folder:

   ```
   git clone https://github.com/DhirazX/scrapbook.git
   cd scrapbook
   ```

3. Build and install it, just for you:

   ```
   cmake --preset install && cmake --build --preset install && cmake --install build/install
   ```

Now open **scrapbook** from your apps, like any other program.

### NixOS, or Nix with flakes

Try it without installing anything:

```
nix run github:DhirazX/scrapbook
```

Or keep it: `nix profile install github:DhirazX/scrapbook`. Run `cachix use dhirazx` first to download it ready-made
instead of building it.

<details>
<summary>In a NixOS configuration</summary>

Add `inputs.scrapbook.url = "github:DhirazX/scrapbook";` to your flake, and
`inputs.scrapbook.packages.${pkgs.stdenv.hostPlatform.system}.default` to `environment.systemPackages`.
For the ready-made version, leave the flake's own `nixpkgs` as it is (no `follows`).
While the repository is private, use `git+ssh://git@github.com/DhirazX/scrapbook` as the address instead.
</details>

### Other Linux

The steps for Fedora work wherever you can get Qt 6.11 or newer, CMake 3.24 and a C++20 compiler; only the names of
the packages differ.

### Update or remove, on Linux

To **update**, close scrapbook, run `git pull` in its folder, and repeat step 3.

To **remove** it, run this in the same folder. Your pages, journal and settings are left alone.

```
cmake --preset install && cmake --build --preset install --target uninstall
```

## Your first page

1. Press **Ctrl+N** for a new page. It is named after the day; change the first line to call it something else.
2. Write on the left. Start a line with `- ` for a list, or `## ` for a heading.
3. Draw on the right. The tools are at the bottom: a pen, boxes, arrows, text and an eraser.
4. Select a few words you wrote and drag them onto the whiteboard.
5. Close the window whenever you like. There is no save button, because everything saves by itself.

For the journal, click **journal** at the top right. It opens on today.

## What it can do

**Writing**
- **Headings, bold and lists** look right as you type. The signs behind them only show where you are editing.
- **Tasks:** type `- [ ] milk` and you get a box to tick.
- **Links:** type `[[` to link to another page. Renaming a page never breaks its links.
- **Your own text files:** Ctrl+O opens any `.md` or `.txt` file and edits it where it is.

**Drawing**
- **Sketchy shapes**, a pen and text, in six colours.
- **Pictures:** paste them, drop them in, or press I.

**Finding and sharing**
- **Search:** Ctrl+F looks through every page and every day.
- **Sidebar:** all your pages in one list. Right-click one to rename, pin, duplicate or throw it away.
- **Export:** Ctrl+E makes a PDF, picture, SVG, Markdown or plain text file.

## Keys worth knowing

On a Mac, use **Cmd** where it says Ctrl.

| Key | What it does |
|---|---|
| Ctrl+N | New page |
| Ctrl+F | Search everything |
| Ctrl+T | Today's journal |
| Ctrl+B | Open or close the sidebar |
| Ctrl+\\ | Only the writing, both, or only the whiteboard |
| Ctrl and + or - | Larger or smaller |
| Ctrl+E | Export |
| **F1** | **All the other keys** |

## Where your notes are

Everything you make is in the **Scrapbook** folder in your home folder. To back it up, copy that folder.

| What | Where |
|---|---|
| Journal | `~/Scrapbook/journal/<date>/entry.md` |
| Pages | `~/Scrapbook/boards/` |
| Older copies | `~/Scrapbook/.backups/` |
| Settings | `~/.config/scrapbook/settings.ini` |
| Your own config, if you made one | `~/.config/scrapbook/config.toml` |

On Windows, the Scrapbook folder is in `C:\Users\<you>\`, and the settings and the config are in `%APPDATA%\scrapbook\`.

(`~` means your home folder. Names that start with a dot are hidden; Ctrl+H shows them in most file managers.)

You can choose other folders for the journal and the pages in the settings. Back those up too, if you do.

**Something went wrong with a page?** Close the app, find the page or day in `.backups/`, and copy the version you want
over the current file. Pages you threw away are in your desktop's trash, or the recycle bin.

## Make it yours

The **settings**, at the bottom of the sidebar, have the font, light and dark mode, colours, text size and paper.

### More control, if you want it

This part is optional. For any font, your own colours or your own keys, press **make a config file** at the bottom of
the settings. That makes a text file with [everything you can set](assets/config/config.toml) explained in it:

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

What it says wins over the settings page, and shows as soon as you save it. The app never changes the file, so it
can live in your dotfiles. Leave `settings.ini` out of those: that is the app's own memory.

With home-manager: `xdg.configFile."scrapbook/config.toml".source = ./scrapbook.toml;`

### Open it with a key

These work whether or not the app is already open:

```
scrapbook --new        # a new page
scrapbook --journal    # today's journal
scrapbook notes.md     # a text file
```

If the terminal cannot find `scrapbook`, use `~/.local/bin/scrapbook`. In Hyprland, for example:

```
bind = SUPER, W, exec, ~/.local/bin/scrapbook --new
```

## For developers

`SPEC.md` has the design. Development builds keep their pages in `~/Scrapbook-dev`, never in your real ones.

```
sudo dnf install libasan libubsan
cmake --preset debug && cmake --build --preset debug && ctest --test-dir build/debug
```

With Nix, `nix develop` has everything you need.

**Windows:** `packaging/windows/package.sh` makes the zip and the installer on Fedora, and `test_package.sh` beside it tries
them in Wine. What it needs is at the top of the script.

**Mac:** `packaging/macos/package.sh` makes the .dmg, on a Mac, and `test_package.sh` beside it tries it.
`.github/workflows/mac.yml` does both on GitHub, for a push to the branch `mac` or by hand.

**Fedora package:** `packaging/scrapbook.spec` is the recipe, and `packaging/make_srpm.sh` packs it with the last commit
into a `.src.rpm` for [COPR](https://copr.fedorainfracloud.org).

The fonts are [Excalifont](https://plus.excalidraw.com/excalifont),
[Liberation Serif](https://github.com/liberationfonts/liberation-fonts) and Fantasque Sans Mono from
[Nerd Fonts](https://github.com/ryanoasis/nerd-fonts), all under the SIL Open Font License.

## Licence

scrapbook is free software under the [GNU General Public License](LICENSE), version 3 or later.
[toml++](https://github.com/marzer/tomlplusplus), which reads the config file, is under the MIT licence.
