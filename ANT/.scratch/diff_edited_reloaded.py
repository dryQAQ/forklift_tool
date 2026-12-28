import json
from pathlib import Path
text = Path("build-perception-profile-store-smoke/run-debug.log").read_text(encoding="utf-8-sig", errors="replace")
edited = reloaded = None
for line in text.splitlines():
    if line.startswith("EDITED "):
        edited = json.loads(line[len("EDITED "):])
    elif line.startswith("RELOADED "):
        reloaded = json.loads(line[len("RELOADED "):])

def walk(a, b, path=""):
    if type(a) != type(b):
        print("TYPE", path, type(a), type(b), a, b); return
    if isinstance(a, dict):
        for k in sorted(set(a) | set(b)):
            if k not in a or k not in b:
                print("KEY", path + "/" + k, a.get(k), b.get(k)); continue
            walk(a[k], b[k], path + "/" + k)
    elif isinstance(a, list):
        if len(a) != len(b):
            print("LEN", path, len(a), len(b)); return
        for i, (x, y) in enumerate(zip(a, b)):
            walk(x, y, path + "/" + str(i))
    elif a != b:
        print("DIFF", path, repr(a), repr(b))

if edited is not None and reloaded is not None:
    walk(edited, reloaded)
else:
    print("missing lines")
