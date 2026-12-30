"""Shows what matters of a log on the page of a GitHub run, where it can be read without signing in.
annotate.py <error|notice> <title> <all|compiler|tests|package> <log>"""
import re
import sys

level, title, kind, name = sys.argv[1:]
try:
    text = open(name, encoding="utf-8", errors="replace").read()
except OSError:
    text = f"(no {name})"
text = re.sub(r"\x1b\[[0-9;]*m", "", text).replace("\r", "")
lines = text.splitlines()


def around(pattern, before, after):
    """The lines that match with some around them, each once."""
    wanted = set()
    for i, line in enumerate(lines):
        if re.search(pattern, line):
            wanted.update(range(max(0, i - before), min(len(lines), i + after + 1)))
    return [lines[i] for i in sorted(wanted)]


if kind == "compiler":
    found = around(r"\b(fatal )?error: |CMake Error|ld: |Undefined symbols|undefined symbol|^ERROR", 0, 4)
    found = [line for line in found if not re.match(r"\[\d+/\d+\]|/\S*(clang|c\+\+)\S* ", line)]
elif kind == "tests":
    found = around(r"FAIL|QFATAL|ERROR: AddressSanitizer|runtime error|\*\*\*(Timeout|Exception|Failed|Not Run)|TypeError|ReferenceError|tests passed", 0, 4)
    found = [line for line in found if not re.search(r": PASS |^\s*\d+: PASS|^PASS |^ok ", line)]
elif kind == "package":
    found = around(r"FAIL|ERROR|[Ee]rror|package\.sh:|prune\.py:|Traceback", 1, 5)
else:
    found = [line for line in lines if not re.match(r"\[\d+/\d+\] Building", line)]
if not found:
    found = ["(nothing recognised; the end of the log:)", *lines[-40:]]

root = re.compile(r"/Users/runner/work/[^/]+/[^/]+/")
parts, part = [], ""
for line in found:
    line = root.sub("", line)[:600]
    if len((part + line).encode()) > 3500:
        parts.append(part)
        part = ""
    part += line + "\n"
parts.append(part)
escape = lambda s: s.replace("%", "%25").replace("\n", "%0A")
for i, part in enumerate(parts[:9], 1): # GitHub keeps ten of a step
    number = f" {i} of {len(parts)}" if len(parts) > 1 else ""
    print(f"::{level} title={escape(title + number).replace(':', '%3A').replace(',', '%2C')}::{escape(part.rstrip())}")
