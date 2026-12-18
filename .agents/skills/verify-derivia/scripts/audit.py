import json
import math
from pathlib import Path
import subprocess
import sys
import tempfile


def require(condition, message):
    if not condition:
        raise ValueError(message)


def audit(data):
    parcels = data["parcels"]
    require(len(parcels) == 2 * data["configuration"]["rings"] ** 2, "parcel count")
    layers = []
    for parcel in parcels:
        require(math.isclose(math.hypot(*parcel["normal"]), 1, abs_tol=1e-12), "position")
        require(all(map(math.isfinite, parcel["field_nT"])), "field")
        last = 0
        for time, masses in parcel["layers"]:
            require(last <= time <= data["elapsed_myr"], "stratigraphy")
            require(len(masses) == 3 and all(x >= 0 for x in masses), "negative mass")
            layers.append(masses)
            last = time
    totals = [math.fsum(column) for column in zip(*layers)]
    errors = []
    for symbol, row in data["elements"].items():
        kg = math.fsum(a * b for a, b in zip(totals, row["fractions"]))
        for key in ("initial_kg", "final_kg"):
            require(math.isclose(kg, row[key], rel_tol=1e-10), symbol)
            errors.append(abs(kg - row[key]) / kg if kg else 0)
    partial = sum(x["coverage"] < 1 - 1e-10 for x in data["elements"].values())
    print(len(parcels), "parcels,", len(data["events"]), "transfers,",
          partial, "partial elements, maximum relative error", max(errors))


def main():
    Path("Workspace").mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir="Workspace") as directory:
        output = Path(directory) / "audit.json"
        command = [sys.argv[1], "--config", "Data/example.json", "--output", str(output)]
        subprocess.run(command, check=True)
        first = output.read_bytes()
        audit(json.loads(first))
        subprocess.run(command, check=True)
        require(first == output.read_bytes(), "unstable replay")


if __name__ == "__main__":
    main()
