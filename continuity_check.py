"""Reject lossy compactions of protected JSON fields. No model calls."""
import json
import sys

PROTECTED = "task goal owner authority revision evidence blockers dissent next".split()

def check(before, after):
    if not isinstance(before, dict) or not isinstance(after, dict):
        return ["invalid object"]
    return [key for key in PROTECTED
            if key not in before or key not in after or before[key] is None
            or json.dumps(before[key], sort_keys=True, allow_nan=False)
            != json.dumps(after[key], sort_keys=True, allow_nan=False)]

if __name__ == "__main__":
    with open(sys.argv[1]) as src, open(sys.argv[2]) as dst:
        lost = check(json.load(src), json.load(dst))
    print(json.dumps({"changed_or_missing": lost}))
    sys.exit(bool(lost))
