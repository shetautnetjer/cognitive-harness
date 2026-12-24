"""Check actual CTest coverage even when a filtered run returns zero."""
import sys
import xml.etree.ElementTree as ET

common = {
    "ptah_typed_evidence",
    "adi_cog_unit_and_adversarial", "adi_cog_cli_self_test",
    "adi_harness_unit_and_adversarial", "adi_harness_cli_self_test",
}
required = {
    "baseline": common,
    "ptah25": common | {"cognitive_checkpoint_export"},
    "standalone": {"ptah_aya_evolve_checkpoint", "ptah_language_checkpoints"},
}
lane, path = sys.argv[1:]
seen = set()
for case in ET.parse(path).iter("testcase"):
    name = case.get("name")
    if not name or name in seen or case.get("status") != "run" or any(
        case.find(tag) is not None for tag in ("skipped", "failure", "error")
    ):
        raise SystemExit(f"{lane}: invalid, repeated or unsuccessful test: {name}")
    seen.add(name)
missing = required[lane] - seen
if missing:
    raise SystemExit(f"{lane}: required tests did not run: {sorted(missing)}")
print(f"{lane}: {len(seen)} tests passed, required coverage present")
