#!/usr/bin/env python3
"""Drags selected words from the notes onto the whiteboard with a real pointer, on a real Wayland
desktop of its own that nobody sees (GNOME's mutter, headless, on a private bus). Qt's offscreen
platform starts drags differently, so it cannot tell whether this works. Exits 77, skipped,
where mutter is missing. Usage: wayland_drag.py <app>"""
import json, os, shutil, subprocess, sys, tempfile, time

try:
    import dbus
except ImportError:
    sys.exit(77)
if not shutil.which("mutter") or not shutil.which("dbus-run-session"):
    sys.exit(77)

if "SCRAPBOOK_OWN_BUS" not in os.environ:
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as work:
        run = os.path.join(work, "run")
        os.mkdir(run, 0o700)
        env = {k: v for k, v in os.environ.items() if k not in ("WAYLAND_DISPLAY", "DISPLAY", "HYPRLAND_INSTANCE_SIGNATURE", "QT_QPA_PLATFORM")}
        env.update(SCRAPBOOK_OWN_BUS=work, GVFS_DISABLE_FUSE="1", GIO_USE_VFS="local", QT_NO_XDG_DESKTOP_PORTAL="1", XDG_RUNTIME_DIR=run, XDG_DATA_HOME=os.path.join(work, "data"),
                   XDG_CONFIG_HOME=os.path.join(work, "config"))
        sys.exit(subprocess.run(["dbus-run-session", "--", sys.executable, __file__, *sys.argv[1:]], env=env).returncode)

work = os.environ["SCRAPBOOK_OWN_BUS"]
page = os.path.join(work, "boards", "p.json")
os.mkdir(os.path.dirname(page))
with open(page, "w") as f:
    json.dump({"version": 2, "name": "Trip", "notes": "# Trip\none two three four\nsecond", "elements": []}, f, indent=2)
with open(os.path.join(work, "settings.ini"), "w") as f:
    f.write("[General]\nsidebarOpen=false\nlastBoard=p\nwritingFont=Handwriting\n")

SIZE = (1240, 800)
desktop = subprocess.Popen(["mutter", "--headless", "--wayland", "--no-x11", "--virtual-monitor", "%dx%d" % SIZE,
                            "--wayland-display", "scrapbook-test"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
app = None
try:
    bus = dbus.SessionBus()
    name = "org.gnome.Mutter.RemoteDesktop"
    for _ in range(100):
        if bus.name_has_owner(name):
            break
        time.sleep(0.1)
    else:
        print("mutter did not start")
        sys.exit(77)
    remote = dbus.Interface(bus.get_object(name, "/org/gnome/Mutter/RemoteDesktop"), name)
    session = dbus.Interface(bus.get_object(name, remote.CreateSession()), name + ".Session")
    session.Start()
    env = dict(os.environ, WAYLAND_DISPLAY="scrapbook-test", QT_QPA_PLATFORM="wayland", SCRAPBOOK_DATA=work)
    app = subprocess.Popen([sys.argv[1]], env=env)
    time.sleep(4 if "debug" in sys.argv[1] else 2)

    at = [0.0, 0.0]
    session.NotifyPointerMotionRelative(-5000.0, -5000.0)

    def move(x, y, steps=14):
        x0, y0 = at
        for i in range(1, steps + 1):
            nx, ny = x0 + (x - x0) * i / steps, y0 + (y - y0) * i / steps
            session.NotifyPointerMotionRelative(nx - at[0], ny - at[1])
            at[:] = nx, ny
            time.sleep(0.016)

    def button(down):
        session.NotifyPointerButton(dbus.Int32(272), down)
        time.sleep(0.1)

    texts = []
    # Twice, as the first must not spoil the second. A few tries each, for a computer too busy to
    # have the window ready: what is broken stays broken however often it is tried.
    for wanted, (x, y) in enumerate([(800, 300), (800, 500)], 1):
        for _ in range(4):
            move(300, 600); button(True); button(False)  # nothing selected
            time.sleep(0.6)  # or it would be a double click
            move(36, 131); button(True); move(150, 131); button(False)
            time.sleep(0.6)
            move(90, 131); button(True); move(130, 140); time.sleep(0.5); move(x, y); time.sleep(0.3); button(False)
            for _ in range(25):
                time.sleep(0.1)
                try:
                    with open(page) as f:
                        saved = json.load(f)
                except ValueError:
                    continue
                texts = [e["text"] for e in saved["elements"]]
                if len(texts) >= wanted:
                    break
            if len(texts) >= wanted:
                break
    good = len(texts) == 2 and all(t.startswith("one two") for t in texts) and saved["notes"].endswith("one two three four\nsecond")
    print("ok" if good else "FAIL", "words dragged onto the whiteboard:", texts)
    sys.exit(0 if good else 1)
finally:
    for process in (app, desktop):
        if process:
            process.terminate()
            try:
                process.wait(5)
            except subprocess.TimeoutExpired:
                process.kill()
