"""End-to-end checks using only a temporary file and a synthetic process variable."""
from hashlib import sha256
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

exporter, ptah = (Path(arg).resolve(strict=True) for arg in sys.argv[1:])
if exporter.parent == ptah.parent:
    raise SystemExit("SDK and Ptah require separate installs")
registry = sha256(b"cfg:fixture,flag:CI_PTAH_FLAG").hexdigest()


def state(kind, value):
    return kind + ":" + ("absent" if value is None else "v" + sha256(value).hexdigest())


def capture(name, epoch, *, omit_flag=False, stale=False):
    try:
        data = config.read_bytes()
    except FileNotFoundError:
        data = None
    file_value = state("file", data)
    flag = state("env", os.environb.get(b"CI_PTAH_FLAG"))
    rows = f"cfg {epoch} {file_value} {file_value}\n"
    if not omit_flag:
        rows += f"flag {epoch - int(stale)} {flag} {flag}\n"
    result = subprocess.run([exporter, str(epoch), registry, "--watch"], input=rows,
                            capture_output=True, text=True, timeout=15)
    if stale:
        if result.returncode != 2 or result.stdout:
            raise RuntimeError(f"stale row must withhold the entire export: {result}")
        print("stale export: exit 2, empty stdout")
        return
    result.check_returncode()
    path = root / name
    path.write_text(result.stdout)
    return path


def check(op, replay, current, verdict, reason):
    program = root / "program"
    program.write_text(f"ptah 1\n{op} ok\nemit ok\n")
    target = "same" if op == "watch" else "2"
    result = subprocess.run([ptah, "--run", program, empty, "--" + op, base,
                             replay, str(current), target],
                            capture_output=True, text=True, timeout=15)
    row = json.loads(result.stdout)
    verified = verdict == "verified"
    if (result.returncode != (0 if verified else 2) or row["verdict"] != verdict
            or row["reason"] != reason or bool(row["receipt"]) != verified):
        raise RuntimeError(f"{op} {replay.name}: expected {verdict}/{reason}, got {result}")
    print(op, replay.name, current, verdict, reason, "receipt=" + str(verified))


with tempfile.TemporaryDirectory() as directory:
    root = Path(directory)
    empty = root / "empty"
    empty.touch()
    config = root / "fixture"
    os.environ["CI_PTAH_FLAG"] = "blue"
    base = capture("original", 1)
    same = capture("unchanged", 2)
    check("watch", same, 2, "verified", "match")
    check("watch", same, 3, "deferred", "stale_checkpoint")
    capture("mixed", 2, stale=True)
    check("watch", capture("missing", 2, omit_flag=True), 2, "deferred", "incomplete_watch")
    config.write_bytes(b"created")
    check("watch", capture("created", 2), 2, "refuted", "behavior_changed")
    config.unlink()
    os.environ["CI_PTAH_FLAG"] = "red"
    check("watch", capture("changed", 2), 2, "refuted", "behavior_changed")
    check("rollback", capture("partial", 3), 3, "refuted", "behavior_changed")
    os.environ["CI_PTAH_FLAG"] = "blue"
    check("rollback", capture("restored", 3), 3, "verified", "match")
