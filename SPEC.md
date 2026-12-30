# scrapbook: v1 spec

Status: everything planned for v1 is built; a week of real use (Phase 3) remains. Last updated 2026-12-23.

A personal, offline, native app for Linux, Windows and macOS with two sections:

- **Pages**: the main thing. Each page is a place to think: notes on the left, a whiteboard on the right. The app opens here.
- **Journal**: one entry per day, typed, in a handwriting font. A quiet corner visited once or twice a day.

The sections share a window and a visual style. They do not share data.

Priorities, in order: opens instantly and feels fast; handwritten-looking text; very pretty journaling.

## 1. Decisions

| Topic | Decision |
|---|---|
| Stack | C++20, Qt 6.11 (QML / Qt Quick), CMake + Ninja |
| Handwriting | A handwriting font (Excalifont), not ink recognition or stylus writing |
| Editor | Live formatting: styled as you type, Markdown signs are hidden, except around the caret |
| Drawings | On pages, beside their notes; never embedded in journal entries |
| Storage | Plain files; journal and pages in separate directories |
| Shapes | Sketchy, Rough.js-style, in v1 |
| Target | Fedora 44, Hyprland, Wayland; Intel UHD graphics; 1920x1080 |
| Install | `cmake --install` into `~/.local`, plus a desktop entry; no AppImage or RPM |

**Why Qt over Rust/egui:** its text editing and styling are far more mature, and text is the heart of this app. The Qt runtime is already on this machine. Rust would catch more memory bugs at compile time; section 7 lists how we compensate.

### Not in v1

Photos in entries, Nepali-specific font support, opening or exporting Excalidraw files, stylus pressure, sync, accounts, AI features, mobile.

Nepali text will still display through the system's Devanagari fonts; it just won't look handwritten. Photos are the likeliest v2 feature, so the storage layout leaves room for them.

## 2. Performance targets

Measured on this laptop with a release build.

| What | Target |
|---|---|
| Launch to being able to type, app recently used | under 300 ms |
| Launch to being able to type, first run after boot | under 1 s |
| Keystroke to screen, 5,000-word entry | no visible lag; under 16 ms of work |
| Pan/zoom, board with 2,000 elements | 60 fps |
| Switching sections | under 100 ms |

How we get there:

- Launch straight into the last page. Load only that page and today's entry.
- Create the calendar, lists and popups the first time they are opened, not at startup.
- Compile QML ahead of time; use the lightweight Basic controls style with our own styling.
- Bundle the fonts in the binary, and load only the one in use; the others wait until the settings show them.
- Show the page first and fill the sidebar right after. It uses the list the pages already have, and each save changes only the rows that differ.
- Print startup timing when `SCRAPBOOK_TIMING=1` is set, and check it at the end of every phase.

## 3. Journal

- One click or Ctrl+2 from anywhere, on today's entry with the cursor ready.
- Previous day, next day, today, and a calendar that marks days with entries.
- Found by the same search as pages (section 4).
- An empty day creates no file.

**Live formatting (v1):** headings, bold, italic, strikethrough, inline code, quotes, bullet and numbered lists, checkboxes, links. Tables and code-block language highlighting are out.

**Lists continue themselves (v1):** Enter in a list item starts the next line with the same marker (`-`, `*`, `+`, the next number, or a fresh `[ ]`), keeping the indentation; quotes continue too. Enter on an empty item removes the marker and ends the list. Enter in the middle of an item splits it. Shift+Enter gives a plain new line. Tab and Shift+Tab indent and outdent list items. Each of these is one undo step, and none apply inside code blocks.

**Tasks are ticked by a click (v1),** in the journal and in page notes: a small hand-drawn box lies over the `[ ]` of a list item, and a click changes that one character to `x` or back, as one undo step. The caret, the keyboard and the scrolling stay where they were. Ctrl+Space does the same on the caret's line, and makes a task of a list item or plain line that is none yet; headings, quotes, rules and code are left alone. What is done is paler and struck through. The brackets stay in the text, only unseen and always as wide as the box (`src/journal/taskboxes.cpp`), so moving, selecting and copying see plain Markdown. Only boxes near what is in view are drawn. Text that cannot be edited cannot be ticked, and nothing in a code block is a box.

**Implementation:** a QML `TextArea` with a C++ `QSyntaxHighlighter` attached to its document. The document text *is* the Markdown, so nothing is converted on save and formatting bugs cannot corrupt an entry.

**Known limits:** the highlighter styles characters, not paragraph layout. Headings at larger sizes, dimmed markers and ruled-paper alignment must be proven in Phase 0. If one fails, we revisit this approach before building on it.

**Proven in Phase 0**: larger headings, dimmed markers and ruled-paper alignment all work. Every line has a fixed 38 px height, so headings sit on the same rules as body text. In a 5,000-word entry, a keystroke costs about 2.5 ms of work. Entries must be loaded through the `TextEdit`'s `text` property; loading straight into the document disables Qt's long-text handling and costs about 28 ms per keystroke.

**Font:** Excalifont (open licence; include its licence file). It has no real bold or italic, so bold will be synthesised or shown by colour or weight; decide by eye in Phase 0. The font is a setting, not hard-coded.

**Other fonts:** everything except drawings can also be in Liberation Serif (the shapes and widths of Times New Roman) or FantasqueSansM Nerd Font, both bundled under the Open Font License. Text on drawings stays in Excalifont: boards store how large their text came out, so another font would shift them. Lines keep their height whatever the font. The Nerd Font is set slightly smaller, because its letters are larger. All four of its faces are included (10 MB): Qt does not imitate a missing bold italic. Changing the font is not an edit.

**No writing ahead.** The journal stops at today: there is no way forward from today, and future days cannot be opened. An entry that already exists on a future date (a wrong clock, say) can still be read and edited, so nothing gets stranded.

**Calendar:** a full page, one month at a time, with a dot on every day that has an entry. Pointing at a day previews it; clicking opens it.

**Look: minimal.** One slim header, always there: the sidebar's button, a small hand-drawn logo and "scrapbook" on the left, the open page or day in the middle with arrows to its neighbours, and pages and journal on the right. It has the colour of the sidebar. The calendar icon only appears in the journal. No badges or decorations. Everything adjustable is on one full page, behind "settings" at the bottom of the sidebar (or Ctrl+,; Escape leads back):

- Appearance: light, dark or follow the system (default light); paper ruled, dotted, grid or plain; three fonts (nerd, the default, handwriting and serif) for the whole app except drawings, whose texts are saved with their size; three text sizes; a few accent colours.
- Folders: where the journal is kept, and where pages are kept, chosen separately.

**Paper:** the journal, and only the journal, lies on paper that looks drawn by hand: short flecks and dots in the ink colour, very faint (no long or curled strokes: they look like hair), with the ruled, dotted or grid lines on top. There is no setting for it. `src/app/paperimage.cpp` draws it once as one seamless tile, in the theme's colours and at the screen's own resolution, the first time the journal is shown and never when the app opens on a page. It moves with the writing. The first version, a realistic grain made by `assets/paper/make_paper.py`, is kept: set `drawn` to false in `qml/JournalView.qml`. The window asks for 8 bits per colour, because Qt may otherwise pick 16-bit colour, which spoils quiet tones.

**The day** stands at the top of the journal's sheet, large, with a pen stroke under it, and takes about a quarter of the height; the writing starts below. It scrolls with the text. The header shows the date only once the large one is out of sight.

**Signs are hidden** (in the journal, in notes and in Markdown files): `**`, `#`, backticks, the address of a link and the like take no room, unless the caret touches what they belong to; then they show, dimmed, to be edited. So a heading becomes one with its first letter. Bullets, the bar beside a quote and rules are drawn over the text by `TaskBoxes`, as the boxes of tasks are. The text in the file is still exactly what was typed. While the mouse is down nothing comes or goes, or words would slide away under it.

**Links to the web** open in the browser with a click, or Ctrl+Enter, both `[words](address)` and bare addresses. As with links to pages, a click in a link that is being edited only places the caret. A right click offers to copy or open a link of either kind; one to a page is copied with its brackets. Only http, https and mailto are opened.

**Text files from elsewhere** (`src/files/`) are opened with Ctrl+O, the folder in the sidebar, or `scrapbook <file>`, and edited where they are, one at a time. They are saved as everything else is, with backups in `.backups/files`, and keep their line ends, byte order mark and missing last line end. A `.txt` stays plain text: nothing is styled and no key makes lists; only addresses are links. Anything that is not UTF-8, or over 2 MB, is not opened; a file that cannot be written is only shown. A file has no whiteboard. Asking for one offers to make a page, which is a copy: the file stays. The desktop entry takes a file but claims no file types, because an entry in `~/.local` would take .txt and .md away from the programs that open them now.

**The writing has three widths**, in the settings: normal (720 px), wide (1040 px) and full. They matter where there is room: the journal, files, and pages with only their writing.

**The writing zooms in small steps** (80, 90, 100, 110, 125 and 140 %), on top of the text size in the settings and for pages and the journal together: Ctrl and +, - or 0 while the writing has the keyboard, Ctrl and the wheel over it, or a pinch. The lines of the paper grow along, what is being read stays where it is, and the step is shown for a moment. The whiteboard has its own zoom, by the same keys while it has the keyboard.

**Exporting** (Ctrl+E, the button at the top, or a right click on a page in the sidebar) makes copies for other programs; `src/export/` does the work, in the background. The writing goes out as PDF, PNG, Markdown (the exact notes) or plain text; the whiteboard as PDF, PNG or SVG; both as a PDF (the drawing on a page of its own), a PNG (side by side) or a folder with Markdown and the drawing. A day of the journal goes out like writing, under its date. In PDFs and pictures the Markdown signs are gone and what they mean is drawn, always in the light colours, on the app's paper or on none. Files go to a remembered folder, at first the documents folder. An export never replaces a file: the next one is "Name (2)". Exporting changes nothing on the page.

**Scrolling is soft everywhere** (`src/app/smoothscroll.cpp`). The page follows the fingers on a touchpad, one and a half times as far, and glides on when they let go quickly; the steps of a wheel, about three and a half lines each, run together into one movement. A click stops it, and so does anything else that moves the page. On the whiteboard scrolling still moves or zooms the board directly.

**The logo,** the word included, is always handwritten, whatever the font.

**Changing a folder never deletes anything.** If the new folder has no entries, existing ones are copied there, compared, and only then does the app switch; the old folder is left as it was. If the new folder already has entries, the app just uses them and merges nothing. If a chosen folder is missing later (an unplugged drive, say), the app says so instead of starting an empty journal there.

## 4. Pages

- **Two halves of one thing:** notes take the left 40%, a whiteboard the right 60%. The line between them moves only while it is dragged (a double click resets it) and is remembered. A strip of words under the top bar, at the right, shows only the writing, both, or only the whiteboard. It is there when a page is opened; once something is picked, written, drawn or clicked it slides up behind the bar and leaves a tab, which brings it down again. Ctrl+\\ goes through the three, and pushing the line all the way to one side hides that half. Hidden writing gets no keys. Each page remembers what it shows, in the settings and not in its file; new pages show both. A dot on the tab tells that there is something on the hidden whiteboard, and a picture added to the writing brings it back. In a window narrower than 760 px the notes go above the drawing. The notes use the same editor, paper and Markdown as the journal.
- **Getting around:** arrows (Alt+Left, Alt+Right) leaf through pages in the order they were made. The first line of the writing is the page's title, `# Name`, and is the same thing as its name: changing either changes the other, and clicking the name at the top renames it too. New pages open with the title there and the cursor on the line below. Other pages, and past days of the journal, open at the top; if they were edited since the app was started, where that was. The caret of a page only looked at waits at its end without pulling the view there: typing goes on at the end, a click or an arrow starts from what is seen (`WritingArea.arrive`).
- **The sidebar** (the button at the top left, or Ctrl+B) lists everything: new page, search, pinned pages, then the rest grouped into today, yesterday, this week and by month; below them the journal's last three days, the calendar and the settings. One click opens a page or day. It is open on the first run and then stays as it was left. In a window narrower than 1000 px it lies over the page instead, never on its own accord, and goes away after a pick, a click outside or Escape; the page under it gets no keys or clicks. Ctrl+P goes to its list: arrows, Return, F2 to rename, Delete, and the Menu key. A right click or the dots on a row rename, pin, duplicate, export or trash a page. A new page is listed at once, but if nothing is put on it, it leaves no file and is gone when another is opened. No folders.
- **Journal days in the sidebar are only named,** with a dot if they have an entry; what was written never shows there, and looking creates no files.
- **Pins** are a list of ids in the settings, so pinning never touches a page's file or its date. Throwing a page away in the app forgets its pin; a page that merely cannot be found keeps it.
- **A duplicate** is a new page, "Name copy", saved like any other, after the open page has been saved.
- **Search is a popup over whatever is open** (Ctrl+F or Ctrl+K), covering page names, notes, text on drawings, and the journal. Nothing behind it changes until a result is picked. Before anything is typed it lists what was worked on lately, so Ctrl+F, Return goes back to the previous page.
- **From notes to drawing:** selected text can be dragged onto the board, which copies it there as one text, with long lines broken; the notes stay as they are. A press on selected text only becomes a drag once the mouse moves; a click places the caret there and ends the selection, as anywhere else. Qt begins such a drag only once its picture has loaded, so it must not be switched off right after it was switched on. Offscreen this does not show; `tests/wayland_drag.py` drags on a real, unseen Wayland desktop.
- **The board ends where it is seen to end:** things dragged or resized stop at its edges, so nothing slips behind the notes or the sidebar. The board itself still goes on in every direction, by moving the view.
- **Links between pages:** typing `[[` in the notes lists the pages under the caret, last used first, narrowed down by typing on; Up, Down, Enter or Tab pick, Escape closes the list. The last choice makes a page with the typed name, without leaving this one. A click on a link (or Ctrl+Enter in it) opens it; with the caret already in the link a click just places the caret, and the brackets never open anything. A link to a page that does not exist is paler, and following it makes the page. A page dragged onto the notes (mime type `application/x-scrapbook-page`, holding its id) becomes a link. At the foot of the notes, "linked from" names the pages that link here. Not in the journal.

The drawing side:

- **Quick by design:** `scrapbook --new` (or `--board`) opens straight onto a blank page, also when the app is already running. The launcher icon offers it as an action, and it can be bound to a key. A blank page is not saved until something is written or drawn, so quick pages leave no clutter.
- Pages can be renamed and moved to the system trash from the sidebar. New ones are named by when they were begun, like "Wednesday evening", until renamed. Pages from before titles get one when shown; their files change only at the next edit. A page with nothing but its first title is blank and is not saved. Journal days keep their dates as names.
- Infinite canvas with pan and zoom toward the cursor.
- Tools: select, pen, rectangle, arrow, text, eraser.
- Select supports move, resize, delete, duplicate and multi-select. *This was missing from the original tool list, but a board is hard to use without it.*
- **Pictures** are pasted (Ctrl+V), dropped, or chosen with the button in the bar (I). They come in at up to half of the view and never above full size; several at once lie side by side and are one undo step. Dropped or pasted on the notes they also go onto the drawing, unless there are words to paste as well. Files are read and kept on a thread. A picture only ever lands on the page it was asked for: leaving the page or closing the app waits for it. Nothing is fetched from the web. Pictures keep their proportions, also when resized together with other things, so they have handles at the corners only; colour, thickness and fill do not touch them.
- Small colour palette, three stroke widths, optional rectangle fill. Colours are stored by name, so boards stay readable in light and dark.
- The eraser removes whole elements, not parts of strokes.
- Undo and redo for every change, kept per board until the app closes.

**Rendering:** one custom C++ `QQuickItem` using Qt's scene graph.

- Each element becomes GPU geometry once, and is rebuilt only when that element changes.
- Pan and zoom change a single transform, not the elements. This is what keeps many strokes smooth.
- Elements outside the view are skipped.
- After a large zoom change, curves are rebuilt at suitable detail once the zoom settles.
- Rejected: `QQuickPaintedItem` and QML `Canvas`, which repaint in software and slow down as strokes accumulate; one QML object per element, which is too heavy.

**Proven in Phase 0**, fullscreen at 1920x1080 on the Intel GPU: 2,000 elements hold 60 fps while panning and zooming. 10,000 stay smooth at normal zoom but drop to about 44 fps when zooming the whole board. The first full view of a 2,000-element board has one 91 ms frame. For Phase 4:

- Vertex count is the main cost: simplify strokes on release and again when building geometry.
- Use feathered edges, not MSAA.
- Limit detail rebuilding to about 4 ms per frame, and spread a board's first build over several frames.
- Keep the element being drawn or dragged out of the large shared batch, because changing one element re-uploads the batch.
- Split very long strokes; one element is limited to 65,535 vertices.

**Sketchy shapes:** our own small version of the Rough.js idea: each line is drawn twice with slight random bowing and offset. Each element stores its random seed, so shapes do not wobble differently on redraw or reopen.

**Pen:** mouse and touchpad points are simplified and smoothed when the stroke ends.

**On opening,** the app shows the last page; the settings can make it a new page or the journal instead.

## 5. Storage

Your data lives outside the project directory, so code changes and git never touch it.

```
~/Scrapbook/
  journal/
    2026-12-22/
      entry.md          # photos can sit beside this in v2
  boards/
    <id>.json           # a page: its name, notes and drawing together
    pictures/           # the pictures on drawings, shared by all pages
  .backups/
    journal/  boards/
```

Settings go in `~/.config/scrapbook/settings.ini`. The journal and boards folders are separate settings; the layout above is the default. A custom folder holds the day folders (or boards) directly, with its backups in a `.backups/` folder inside it. Only the installed app (the `install` CMake preset) uses `~/Scrapbook/`. Every other build uses `~/Scrapbook-dev/` and says "dev" in its title, so testing never touches real entries. `SCRAPBOOK_DATA` overrides both, for tests.

**The user's own config** is `config.toml`, beside `settings.ini`, and optional. The settings page can make it, with everything that can be set as comments; after that the app only reads it.

- What it says wins over the settings page, which shows such a setting as "from config.toml" and does not let it be changed there. `settings.ini` keeps the page's own choices, and what the app remembers.
- It sets the look, the font, size, line height and width of the writing, the colours of the light and dark modes, and the app's shortcuts.
- The file and its folder are watched, so a change shows at once, also when an editor or Nix puts a new file in the old one's place.
- A mistake is explained with its line, and only that value is left out. A file that is not TOML at all changes nothing: the last good values stay, or the usual ones at launch.
- A key set here is taken away from the action that had it by default. Keys need Ctrl, Alt or Super (F1 to F35 can stand alone), and those of the writing and the whiteboard, such as Ctrl+C and Ctrl+Z, cannot be used.
- The comments in `assets/config/config.toml` give the usual values; a test compares its colours with `Theme.qml`.

Board file:

```json
{
  "version": 2,
  "name": "Ideas",
  "notes": "# Plan\n- first",
  "elements": [
    { "id": "a1", "type": "rect", "x": 0, "y": 0, "w": 200, "h": 120,
      "color": "ink", "filled": false, "thickness": 1, "seed": 48213 }
  ]
}
```

A page with links that were picked is version 3, with one more line after its notes, from the text of each link to the id of its page:

```json
  "links": {"Trip plan":"20261223-181502-k3f9"},
```

**Links go by id, not by name,** since names repeat and change. Renaming a page therefore writes no other file: a page that links to it shows the new name when opened, like a missing title without counting as an edit, and stores it with its next real one. (A link in the title line keeps its text, or the page itself would be renamed.) Two pages of one name linked from one page are told apart by date: `[[Plan]]` and `[[Plan (9 Dec)]]`. A link without an entry, typed by hand or by another program, goes by name: exact spelling first, then ignoring case, and of several the page made last. A link whose page was deleted is just missing, even if another page has its name. Opening pages, following links to pages that exist and finding out what links here write nothing. What links where is collected while the list reads the notes anyway.

**Pictures** are files in `pictures/`, their bytes kept exactly, named after them: the first 32 hex digits of the SHA-256 and the ending of what they really are (png, jpg, gif, bmp, svg; webp if Qt can read it). A page holds only `{"id", "type": "picture", "picture": <file name>, "x", "y", "w", "h"}` and is then version 4, always with lines for notes and links, so that an older app refuses it. A file never changes and the app never deletes one, so undo, copies, backups and pages from the trash always find theirs; changing the boards folder copies them too. A page whose picture file is missing opens and saves as usual. A damaged file is copied to `pictures/.damaged/` and replaced when the same picture is added again. Refused: over 64 megapixels or 100 MB (SVG: 10 MB), whatever does not decode, and SVGs that name other files, since Qt would open them.

List order is drawing order. A page without notes is written as version 1, without the `notes` line, exactly as before notes existed; so older files are never rewritten just by opening them, and an older app refuses a page whose notes or links it would drop. `version` allows later format changes. The app refuses to overwrite a file from a newer version.

**Not losing data is the one hard rule:**

- Autosave about 500 ms after the last change, and on day or board switch, focus loss and close.
- Write to a temporary file, then atomically replace the original (`QSaveFile`).
- Copy the old version to `.backups/` before the first change to a file each day, and again before text is cut from an entry that has grown well past today's backups, so wiping a day's writing always leaves a copy. A page's notes are measured on their own, so a large drawing cannot hide their loss. Keep the last 30 copies per file.
- Text that is replaced by the version on disk is kept in `.backups/` first.
- A hidden section never receives keys.
- If a file changed on disk since it was loaded, ask instead of overwriting.
- If a save fails, show it clearly and keep the text in memory.
- If a board cannot be read, leave it untouched and say so.
- Only one instance runs; launching again asks the first window to come forward.

## 6. Project layout

Root: `/home/dhiraz/Documents/scrapbook`

```
SPEC.md
CMakeLists.txt
src/
  main.cpp
  journal/      # entry storage, highlighter, search
  board/        # elements, pictures, storage, undo, rough shapes, canvas item
  common/       # atomic saving, backups, settings, the user's config
  third_party/  # toml++, which reads config.toml
qml/            # window, journal view, board view, theme
assets/fonts/
assets/config/  # config.toml as it is first made
assets/paper/   # the journal's paper, and the script that makes it
packaging/      # desktop entry, icon
tests/
build/          # generated, ignored by git
```

What the systems do in different ways is in pairs of files that end in `_unix.cpp` (Linux and macOS) and `_windows.cpp`: saving to the disk itself (`platform`), changing a folder (`foldercopy`) and having one window (`instancelock`). Everything else is shared. The Windows version is built on Fedora with MinGW and packed by `packaging/windows/package.sh`; its pages are in `C:\Users\<you>\Scrapbook` and its settings in `%APPDATA%\scrapbook`. The Mac version is made on a Mac, or by GitHub (`.github/workflows/mac.yml`), with `packaging/macos/package.sh`; it uses the same folders as Linux, and `likeMac()` decides about keys and scrolling. Tests that differ use `tests/onsystem.h`.

Storage, undo and shape code must not depend on QML, so they can be tested without a window.

The one dependency beyond Qt is toml++ 3.4.0 (MIT), a single header kept in `src/third_party/toml++` with its licence.

Packages needed to build:

```
sudo dnf install qt6-qtbase-devel qt6-qtdeclarative-devel libasan libubsan
```

## 7. Working rules

- One phase at a time. Stop at the end of each for you to test.
- Commit when a phase or a self-contained piece works.
- Ask before adding any dependency beyond Qt.
- Back up `~/Scrapbook` before changing any code that saves files.
- Memory safety: debug builds use the address and undefined-behaviour sanitizers with warnings enabled; use Qt parent ownership or smart pointers, no bare `new` without an owner.
- Automated tests are required for saving, loading, backups, undo and search. Looks are checked by eye.

## 8. Phases

**0. Skeleton and risk check.** Git repository, build, window, bundled font, timing output. Two throwaway experiments: the live-formatted editor, and 2,000 strokes panning on the canvas.
*Done when:* both experiments look and feel right to you, and launch time is on target.

**1. Journal.** Today's entry, live formatting, safe saving and backups, day navigation, calendar, search, desktop entry and local install.
To install or update: `cmake --preset install && cmake --build --preset install && cmake --install build/install`.
*Done when:* save and backup tests pass, killing the app mid-typing loses at most the last second, and you can launch it from your app launcher.

**2. Styling.** Your visual direction, applied to the journal and shared theme.
*Done when:* you think it is pretty.

**3. A week of real use.** Write in it daily; fix only what annoys you.
*Done when:* seven days pass with no lost text and no major irritations.

**4. Whiteboard.** (Started before the week of Phase 3 is over, by choice.) Storage and canvas first, then pen, shapes and text, then selection, eraser and undo.
*Done when:* storage and undo tests pass and a 2,000-element board pans at 60 fps.

**5. Finish.** Icon, keyboard shortcuts (F1 shows them), clean install and uninstall, short README.
*Done when:* a clean checkout builds and installs with the documented commands.

## 9. Still open

None of these block Phase 0.

- Final name ("scrapbook" for now).
