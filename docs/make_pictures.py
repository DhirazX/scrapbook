#!/usr/bin/env python3
"""Makes the pictures and the film in the README, from made-up pages, with the development build:
    docs/make_pictures.py build/release/scrapbook
Needs Pillow and ffmpeg, and for the film dbus-python and GNOME's mutter, which runs unseen so that a
real pointer can be used. Nothing appears on the screen, and no real pages are touched."""
import bisect, datetime, json, math, os, subprocess, sys, tempfile, time
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

app, here = Path(sys.argv[1]).resolve(), Path(__file__).resolve().parent
only = sys.argv[2:]
WAIT = ["F12"] * 14


def rect(x, y, w, h, color="ink", filled=False):
    return dict(type="rect", x=x, y=y, w=w, h=h, color=color, filled=filled)


def words(x, y, text, color="ink", size=28):
    return dict(type="text", x=x, y=y, w=len(text) * size * 0.52, h=size * 1.28, color=color, text=text, fontSize=size)


def arrow(x, y, w, h, color="ink"):
    return dict(type="arrow", x=x, y=y, w=w, h=h, color=color)


def stroke(points, color="ink", thickness=1):
    x, y = points[0]
    smooth = []
    for (ax, ay), (bx, by) in zip(points, points[1:]):
        smooth += [((ax + (bx - ax) * i / 8) - x, (ay + (by - ay) * i / 8) - y) for i in range(8)]
    return dict(type="stroke", x=x, y=y, points=[round(v, 2) for p in smooth for v in p], color=color, thickness=thickness)


def page(name, notes, elements=()):
    for i, e in enumerate(elements):
        e.setdefault("thickness", 1)
        e.update(id="e%011d" % i, seed=4066398770 + i * 7919)
    return dict(version=2, name=name, notes="# %s\n%s" % (name, notes), elements=list(elements))


TRIP = page("Trip to Pokhara", """
## The plan
- bus at **seven**, by the window
- lake first, *then* the hill
- ask Asha about the [[Budget]]

## To do
- [x] book a room
- [ ] pack a jacket
- [ ] charge the camera

> Take it slow.

The way up: https://openstreetmap.org""", [
    rect(0, 0, 190, 90, "blue", True), words(26, 26, "Kathmandu"),
    arrow(200, 48, 170, 60), words(236, 24, "7 hours", "orange", 22),
    rect(380, 70, 170, 90, "green", True), words(408, 97, "Pokhara"),
    arrow(440, 172, -80, 110), arrow(490, 172, 60, 100),
    rect(250, 292, 170, 80, "blue"), words(284, 314, "the lake"),
    rect(480, 284, 150, 80, "orange"), words(510, 306, "the hill"),
    stroke([(-40, 420), (30, 300), (65, 350), (115, 245), (190, 420)], "purple", 2),
    stroke([(88, 302), (105, 312), (118, 298), (139, 304)], "purple", 1),
    words(20, 446, "up at sunrise!", "red", 26), arrow(212, 450, 258, -72, "red"),
])
BUDGET = page("Budget", "\n- bus: 1200\n- room: 1800\n", [rect(0, 0, 100, 60)])
IDEAS = page("Birthday ideas", "\n- a small **scrapbook**\n", [rect(0, 0, 100, 60)])
MORNING = """## Morning
Woke up before the alarm. The light in the kitchen was *really* good, so I sat there for a while and did nothing at all.

- tea, twice
- a **long** walk by the river
- [x] water the plants
- [ ] call home

> Slow is smooth.
"""


def fill(work, settings, pages=(TRIP, IDEAS, BUDGET)):
    (work / "boards").mkdir(parents=True)
    now = datetime.datetime.now()
    for i, p in enumerate(pages):
        made = now - datetime.timedelta(hours=i + 1)
        file = work / "boards" / (made.strftime("%Y%m%d-%H%M%S") + "-demo.json")
        file.write_text(json.dumps(p, ensure_ascii=False, indent=2))
        os.utime(file, (made.timestamp(),) * 2)
        if i == 0:
            settings = "lastBoard=%s\n" % file.stem + settings
    for ago in (0, 1):
        day = work / "journal" / (datetime.date.today() - datetime.timedelta(days=ago)).isoformat()
        day.mkdir(parents=True)
        (day / "entry.md").write_text(MORNING)
    (work / "settings.ini").write_text("[General]\n" + settings)


def run(work, keys, settings="", args=(), pages=(TRIP, IDEAS, BUDGET)):
    fill(work, settings, pages)
    shot = work / "shot.png"
    env = dict(os.environ, SCRAPBOOK_DATA=str(work), SCRAPBOOK_SHOT=str(shot), SCRAPBOOK_KEYS=",".join(WAIT + keys),
               QT_QPA_PLATFORM="offscreen", QT_QUICK_BACKEND="rhi", QSG_RHI_BACKEND="opengl")
    subprocess.run([app, *args], env=env, check=True)
    return shot


def still(name, work, *args, **more):
    if only and name not in only:
        return
    Image.open(run(work / name, *args, **more)).convert("RGB").quantize(200, dither=Image.Dither.NONE).save(here / (name + ".png"), optimize=True)


def film(work):
    """In a session of its own, see below; here the pictures are put together."""
    frames, log = work / "frames", work / "pointer.json"
    for folder in (frames, work / "run"):
        folder.mkdir(parents=True)
    (work / "run").chmod(0o700)
    fill(work / "film", "sidebarOpen=true\n")
    env = {k: v for k, v in os.environ.items() if k not in ("WAYLAND_DISPLAY", "DISPLAY", "HYPRLAND_INSTANCE_SIGNATURE")}
    env.update(XDG_RUNTIME_DIR=str(work / "run"), XDG_DATA_HOME=str(work / "data"), XDG_CONFIG_HOME=str(work / "config"),
               GVFS_DISABLE_FUSE="1", GIO_USE_VFS="local", QT_NO_XDG_DESKTOP_PORTAL="1")
    subprocess.run(["dbus-run-session", "--", sys.executable, __file__, str(app), "--act", str(work)], env=env, check=True,
                   stderr=subprocess.DEVNULL)
    pointer, (picked, dropped, begun) = json.loads(log.read_text())
    times = [t for t, _, _ in pointer]
    font = ImageFont.truetype(str(here.parent / "assets/fonts/Excalifont-Regular.ttf"), 34)
    files = [f for f in sorted(frames.iterdir()) if int(f.stem) >= begun][:-3]  # the last ones may be half written
    listing = []
    for i, file in enumerate(files):
        at = int(file.stem)
        image = Image.open(file)
        # The pointer, and what hangs from it during a drag, are not part of the window.
        known = bisect.bisect(times, at) - 1
        if known >= 0:
            _, x, y = pointer[known]
            over = Image.new("RGBA", (image.width * 2, image.height * 2))
            draw = ImageDraw.Draw(over)
            if picked < at < dropped:
                draw.rounded_rectangle((x * 2 - 24, y * 2 - 34, x * 2 + 224, y * 2 + 34), 16, "#fffdf8", "#e4dccb", 2)
                draw.text((x * 2 + 8, y * 2 - 24), "book a room", "#2f2a26", font)
            shape = [(0, 0), (0, 34), (8, 27), (14, 40), (20, 37), (14, 25), (25, 25)]
            draw.polygon([(x * 2 + a, y * 2 + b) for a, b in shape], "#2f2a26", "#ffffff", 3)
            over = over.resize(image.size, Image.Resampling.LANCZOS)
            image.paste(over, (0, 0), over)
        image.save(file, quality=96)
        after = int(files[i + 1].stem) if i + 1 < len(files) else at + 1500
        listing.append("file '%s'\nduration %.3f\n" % (file, (after - at) / 1000))
    (work / "list.txt").write_text("".join(listing) + "file '%s'\n" % files[-1])
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-f", "concat", "-safe", "0", "-i", str(work / "list.txt"), "-vf",
                    "setpts=PTS/1.4,fps=25,scale=960:-1:flags=lanczos,split[a][b];[a]palettegen=max_colors=128:stats_mode=diff[p];"
                    "[b][p]paletteuse=dither=none:diff_mode=rectangle", str(here / "scrapbook.gif")], check=True)


def act(work):
    import dbus
    name = "org.gnome.Mutter.RemoteDesktop"
    desktop = subprocess.Popen(["mutter", "--headless", "--wayland", "--no-x11", "--virtual-monitor", "1240x800",
                                "--wayland-display", "scrapbook-film"], stdout=subprocess.DEVNULL)
    window = None
    try:
        bus = dbus.SessionBus()
        while not bus.name_has_owner(name):
            time.sleep(0.1)
        remote = dbus.Interface(bus.get_object(name, "/org/gnome/Mutter/RemoteDesktop"), name)
        session = dbus.Interface(bus.get_object(name, remote.CreateSession()), name + ".Session")
        session.Start()
        window = subprocess.Popen([app, "--board"], env=dict(
            os.environ, WAYLAND_DISPLAY="scrapbook-film", QT_QPA_PLATFORM="wayland", SCRAPBOOK_DATA=str(work / "film"),
            SCRAPBOOK_FILM=str(work / "frames"), SCRAPBOOK_SHOT=str(work / "last.png"), SCRAPBOOK_KEYS=",".join(["F12"] * 900)))
        time.sleep(2.5)
        now = lambda: int(time.time() * 1000)
        log, at = [], [0.0, 0.0]
        session.NotifyPointerMotionRelative(-5000.0, -5000.0)

        def move(x, y, seconds=0.24, even=False):
            steps = max(2, round(seconds / 0.016))
            x0, y0 = at
            for i in range(1, steps + 1):
                t = i / steps
                t = t if even else t * t * (3 - 2 * t)
                nx, ny = x0 + (x - x0) * t, y0 + (y - y0) * t
                session.NotifyPointerMotionRelative(nx - at[0], ny - at[1])
                at[:] = nx, ny
                log.append((now(), round(nx), round(ny)))
                time.sleep(0.016)

        def press(down):
            session.NotifyPointerButton(dbus.Int32(272), down)
            time.sleep(0.04)

        def click(x, y):
            move(x, y); press(True); press(False)

        def key(sym):
            session.NotifyKeyboardKeysym(dbus.UInt32(sym), True)
            session.NotifyKeyboardKeysym(dbus.UInt32(sym), False)

        def write(text, pace=0.03):
            for c in text:
                key(0xFF0D if c == "\n" else ord(c))
                time.sleep(pace)

        def draw(tool, *points, seconds=0.26, even=False):
            move(*points[0]); key(ord(tool)); time.sleep(0.05); press(True)
            for p in points[1:]:
                move(*p, seconds=seconds, even=even)
            press(False)
            time.sleep(0.05)

        begun = now()
        # Escape lets go of the last thing drawn, or it would take the next colour too.
        write("## Weekend trip\n- bus at **seven** \n[ ] book a room\npack a jacket")
        time.sleep(0.2)
        move(700, 330, 0.01)
        key(0xFF1B); click(974, 764)
        draw("r", (680, 180), (860, 265))
        key(0xFF1B); click(910, 764)
        draw("r", (950, 330), (1170, 420))
        key(0xFF1B); click(889, 764)
        draw("a", (872, 240), (942, 340))
        key(0xFF1B); click(996, 764)
        hills = [(680 + 5 * i, 560 - 55 * math.sin(i / 4.6) - 1.3 * i) for i in range(46)]
        draw("p", *hills, seconds=0.016, even=True)
        move(324, 207, 0.35); press(True); move(454, 207); press(False)
        time.sleep(0.2)
        move(380, 207, 0.15); press(True); picked = now() + 100
        move(410, 214, 0.15); time.sleep(0.1); move(1060, 375, 0.6); time.sleep(0.12)
        dropped = now(); press(False)
        time.sleep(0.35)
        click(306, 207)
        time.sleep(0.6)
        click(90, 219)  # another page, from the sidebar
        time.sleep(1.8)
        (work / "pointer.json").write_text(json.dumps([log, [picked, dropped, begun]]))
    finally:
        for process in (window, desktop):
            if process:
                process.terminate()
                process.wait(5)


if only[:1] == ["--act"]:
    act(Path(only[1]))
    sys.exit()
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as folder:
    work = Path(folder)
    if not only or "film" in only:
        film(work)
    still("page", work, WAIT, "sidebarOpen=true\n")
    still("journal", work, WAIT, "sidebarOpen=true\n", ["--journal"])
    still("dark", work, WAIT, "sidebarOpen=false\ncolorMode=Dark\n")
