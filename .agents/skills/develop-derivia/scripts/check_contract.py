"""Compare the human parameter tables with the committed example."""
import json
from pathlib import Path

root = Path(__file__).resolve().parents[4]
controls = json.loads((root / "Data/example.json").read_text(encoding="utf-8"))
processes = controls.pop("processes")
tables = [{}, {}]
section = None
for line in (root / "Docs/Simulation.md").read_text(encoding="utf-8").splitlines():
    if line.startswith("| Parameter |"):
        section = 0
    elif line.startswith("| Key in processes |"):
        section = 1
    elif not line.startswith("|"):
        section = None
    elif section is not None and not line.startswith("| ---"):
        key, value, description = [s.strip() for s in line.strip("|").split("|")]
        if not description or key in tables[section]:
            raise ValueError(f"Missing explanation or duplicate key: {key}")
        try:
            value = json.loads(value)
        except json.JSONDecodeError:
            pass
        tables[section][key] = value

for expected, actual in zip((controls, processes), tables):
    for key in expected.keys() | actual.keys():
        if key not in expected or key not in actual or expected[key] != actual[key]:
            raise ValueError(f"Configuration and handbook disagree on {key}")
print(f"Verified {len(controls) + len(processes)} documented settings")
