import json
import os
import pathlib
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
CORPUS = ROOT / "tests" / "programs"
TRUMAN = os.environ.get("TRUMAN", str(ROOT / "build" / "truman"))
TAYLOR = os.environ.get("TAYLOR", str(ROOT.parent / "taylor" / "build" / "taylor"))
FETCHED_TERRYC = ROOT / "build" / "_deps" / "terryc-build" / "terryc"
TERRYC = os.environ.get("TERRYC", str(FETCHED_TERRYC if FETCHED_TERRYC.exists() else ROOT.parent / "terryc" / "build" / "terryc"))
FAULTS = ["NONE", "ILLEGAL", "BADTRIT", "MEMORY", "DIVZERO", "STACK", "VERSION", "BUDGET"]
DEFAULT_MEMORY = 59049
DEFAULT_BUDGET = 1000000


def wrap(x, n):
    h = (3 ** n - 1) // 2
    return (x + h) % 3 ** n - h


def register(regs, name):
    return wrap(regs[ord(name[1]) - ord("a")], 9 * int(name[0]))


def check(name, workdir):
    expect = json.loads((CORPUS / f"{name}.json").read_text())
    program = pathlib.Path(workdir) / f"{name}.ter"
    terry = pathlib.Path(workdir) / f"{name}.try"
    built = subprocess.run([TRUMAN, str(CORPUS / f"{name}.tru"), "-o", str(program), "--emit-terry", str(terry)],
                           capture_output=True, text=True)
    if built.returncode != 0:
        return f"does not compile: {built.stderr.strip()}"
    reassembled = pathlib.Path(workdir) / f"{name}.terryc.ter"
    standalone = subprocess.run([TERRYC, str(terry), "-o", str(reassembled)], capture_output=True, text=True)
    if standalone.returncode != 0:
        return f"emitted TERRY does not assemble with terryc: {standalone.stderr.strip()}"
    if reassembled.read_bytes() != program.read_bytes():
        return "terryc assembles the emitted TERRY into a different program"
    run_dir = pathlib.Path(workdir) / name
    run_dir.mkdir()
    dump = run_dir / "dump.jsonl"
    args = [TAYLOR, "run", str(program), "--memory", str(expect.get("memory", DEFAULT_MEMORY)), "--budget",
            str(expect.get("budget", DEFAULT_BUDGET)), "--dump", str(dump),
            "--input-values", ",".join(str(v) for v in expect.get("input", []))]
    if expect.get("files"):
        args.append("--allow-files")
    run = subprocess.run(args, capture_output=True, cwd=run_dir)
    final = json.loads(dump.read_text().splitlines()[0])
    stop = expect["stop"]
    if "fault" in stop:
        if final["mode"] != "fault" or FAULTS[final["fault"]] != stop["fault"]:
            return f"expected fault {stop['fault']}, got {final['mode']} {FAULTS[final['fault']]}"
    elif final["mode"] != "exit" or final["exitStatus"] != stop["exit"]:
        return f"expected exit {stop['exit']}, got {final['mode']} {FAULTS[final['fault']]} status {final['exitStatus']}"
    for reg, want in expect.get("registers", {}).items():
        got = register(final["regs"], reg)
        if got != want:
            return f"{reg} is {got}, expected {want}"
    if "stdout" in expect and run.stdout.decode() != expect["stdout"]:
        return f"stdout {run.stdout.decode()!r} differs from {expect['stdout']!r}"
    return None


def main():
    names = sorted(p.stem for p in CORPUS.glob("*.tru"))
    failures = 0
    with tempfile.TemporaryDirectory() as tmp:
        for name in names:
            problem = check(name, tmp)
            if problem:
                failures += 1
                print(f"FAIL {name}: {problem}")
    print(f"{len(names) - failures}/{len(names)} TRUMAN programs pass")
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
