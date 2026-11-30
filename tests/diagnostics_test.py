import json
import os
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
TRUMAN = os.environ.get("TRUMAN", str(ROOT / "build" / "truman"))
CASES = ROOT / "tests" / "diagnostics"


def expected(path):
    want = []
    for line in path.read_text().splitlines():
        m = re.match(r"# error: (\d+):(\d+) (.*)", line)
        if not m:
            break
        want.append({"line": int(m.group(1)), "column": int(m.group(2)), "message": m.group(3)})
    return want


def main():
    failures = 0
    cases = sorted(CASES.glob("*.tru"))
    for path in cases:
        want = expected(path)
        out = subprocess.run([TRUMAN, str(path), "--json", "--check"], capture_output=True, text=True)
        got = json.loads(out.stdout)
        human = subprocess.run([TRUMAN, str(path), "--check"], capture_output=True, text=True)
        lines = [f"{path}:{d['line']}:{d['column']}: error: {d['message']}" for d in want]
        if out.returncode != 1 or got != want or human.returncode != 1 or human.stderr.splitlines() != lines:
            failures += 1
            print(f"FAIL {path.name}: expected {want}, got {got}")
    print(f"{len(cases) - failures}/{len(cases)} diagnostic cases pass")
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
