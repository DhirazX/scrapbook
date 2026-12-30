"""Takes out of an app what macdeployqt puts in and scrapbook does not use: prune.py <app>.
Runs before signing. Frameworks go only when nothing that stays asks for them."""
import re
import shutil
import subprocess
import sys
from pathlib import Path

contents = Path(sys.argv[1]) / "Contents"
plugins, frameworks, qml = contents / "PlugIns", contents / "Frameworks", contents / "Resources" / "qml"

# No tls or network: the app never goes online. The rest are for tools, or for kinds of files it does not open.
keep = {"platforms": {"libqcocoa.dylib"}, "iconengines": {"libqsvgicon.dylib"},
        "imageformats": {f"libq{kind}.dylib" for kind in ("gif", "ico", "jpeg", "svg", "tiff", "webp")}}
for folder in list(plugins.iterdir()):
    if folder.name == "quick": # those of the QML modules
        continue
    if folder.name not in keep:
        shutil.rmtree(folder)
        continue
    for file in list(folder.iterdir()):
        if file.name not in keep[folder.name]:
            file.unlink()
    lost = keep[folder.name] - {file.name for file in folder.iterdir()}
    if lost:
        sys.exit(f"prune.py: missing {folder.name}: {', '.join(sorted(lost))}")
if lost := [name for name in keep if not (plugins / name).is_dir()]:
    sys.exit(f"prune.py: missing {', '.join(lost)}")

# Only the Basic style is used.
for style in ("Fusion", "Imagine", "Material", "Universal", "FluentWinUI3", "Windows", "macOS", "iOS"):
    shutil.rmtree(qml / "QtQuick" / "Controls" / style, ignore_errors=True)
shutil.rmtree(qml / "QtQuick" / "NativeStyle", ignore_errors=True)
for pattern in ("*.qmltypes", "*.prl", "*.a"):
    for file in list(qml.rglob(pattern)):
        file.unlink()

# The plugins of the modules lie elsewhere, with links to them. Those without a link belonged to what went.
linked = {link.resolve() for link in qml.rglob("*") if link.is_symlink()}
if linked and (plugins / "quick").is_dir():
    for file in list((plugins / "quick").iterdir()):
        if file.resolve() not in linked:
            file.unlink()
for link in qml.rglob("*"):
    if link.is_symlink() and not link.exists():
        sys.exit(f"prune.py: {link} leads nowhere")


def binary(framework):
    return framework / "Versions" / "A" / framework.stem


def wanted(file):
    listing = subprocess.run(["otool", "-L", str(file)], check=True, capture_output=True, text=True).stdout
    return set(re.findall(r"/(\w+\.framework)/", listing)) | set(re.findall(r"/([\w.+-]+\.dylib) \(", listing))


needed, todo = set(), [contents / "MacOS" / "scrapbook", *plugins.rglob("*.dylib"), *(f for f in qml.rglob("*.dylib") if not f.is_symlink())]
while todo:
    for name in wanted(todo.pop()) - needed:
        place = frameworks / name
        if place.exists():
            needed.add(name)
            todo.append(binary(place) if place.suffix == ".framework" else place)
for place in list(frameworks.iterdir()):
    if place.name not in needed:
        shutil.rmtree(place) if place.is_dir() else place.unlink()
print("kept:", ", ".join(sorted(needed)))
