"""Cross-check the exported ledger without linking the C++ kernel."""
import json
import math
from pathlib import Path
import subprocess
import sys
import tempfile

STACKS = ("crust", "mantle", "melt", "fluid")


def require(condition, message):
    if not condition:
        raise ValueError(message)


def layers(data):
    for parcel_id, parcel in enumerate(data["parcels"]):
        require(math.isclose(math.hypot(*parcel["normal"]), 1, abs_tol=1e-12), "position")
        require(all(map(math.isfinite, parcel["field_nT"])), "field")
        for stack in STACKS:
            last = 0
            for layer in parcel[stack]:
                require(last <= layer["time_myr"] <= data["elapsed_myr"], "stratigraphy")
                last = layer["time_myr"]
                yield layer["origin"], (parcel_id, stack), layer


def audit(initial, data):
    require(data["format"] == "derivia.crust.v3", "snapshot format")
    mesh = data["mesh"]
    count = 10 * 4 ** data["configuration"]["mesh_level"] + 2
    require(len(data["parcels"]) == count == len(mesh["centers"]) == len(mesh["solid_angles"]), "parcel count")
    geometry = ("type", "centers", "solid_angles", "edges")
    require(all(initial["mesh"][key] == mesh[key] for key in geometry), "fixed geometry")
    rows = mesh["overlaps"]
    require(len(rows) == count, "target count")
    source_area = [0.] * count
    shares = [0.] * count
    for i, row in enumerate(rows):
        require(math.isclose(math.fsum(a for _, a, _ in row), mesh["solid_angles"][i], rel_tol=1e-9), "cell coverage")
        for j, area, weight in row:
            require(0 <= j < count and area > 0 and 0 < weight <= 1, "invalid overlap")
            source_area[j] += area
            shares[j] += weight
    require(all(math.isclose(x, 1, rel_tol=1e-11) for x in shares), "source conservation")
    require(all(math.isclose(w, a / source_area[j], rel_tol=1e-11)
                for row in rows for j, a, w in row), "incorrect weights")
    print("Maximum source fraction error", max(abs(x - 1) for x in shares))
    require(math.isclose(math.fsum(mesh["solid_angles"]), 4 * math.pi, rel_tol=1e-12), "surface area")
    require(all(x > 0 for x in mesh["solid_angles"]), "positive cells")
    edges = {(a, b) for a, b, _, _ in mesh["edges"] if 0 <= a < b < count}
    require(len(edges) == len(mesh["edges"]) == 3 * count - 6, "unique shared edges")
    for i, parcel in enumerate(initial["parcels"]):
        require(math.dist(parcel["normal"], mesh["centers"][i]) < 1e-12, "initial site")
    names = data["element_order"]
    basis = [data["elements"][name]["fractions"] for name in names]

    def material(row):
        kg = row["kg"]
        elements = row.get("elements_kg")
        if elements is None:
            elements = [sum(x * y for x, y in zip(kg, weights)) for weights in basis]
        require(len(kg) == 3 and len(elements) == len(names), "material shape")
        require(all(math.isfinite(x) and x >= 0 for x in kg + elements), "invalid mass")
        require(math.isclose(sum(elements), sum(kg), rel_tol=1e-9), "layer closure")
        return kg + elements

    # Debit each parent against its original deposit, including surviving material.
    parents = {}
    budgets = {}
    start = []
    for key, location, row in layers(initial):
        parents[key] = (location, 0)
        amount = material(row)
        budgets[key] = amount.copy()
        start.append(amount)
    scale = {k: v.copy() for k, v in budgets.items()}
    previous = max(parents)
    for event in data["events"]:
        key, parent = event["id"], event["parent"]
        require(key == previous + 1, "nonsequential id")
        previous = key
        if not parent:
            require(event["process"] in ("transform", "relocation") and not any(event["kg"]), "massless event")
            continue
        location, time = parents[parent]
        require(location == (event["from"], event["source"]), "wrong source")
        require(time == event["source_myr"] < event["time_myr"], "causal order")
        amount = material(event)
        budgets[parent] = [x - y for x, y in zip(budgets[parent], amount)]
        budgets[key] = amount.copy()
        scale[key] = amount
        parents[key] = ((event["to"], event["destination"]), event["time_myr"])

    end = []
    for key, location, row in layers(data):
        require(parents[key] == (location, row["time_myr"]), "wrong deposit")
        amount = material(row)
        budgets[key] = [x - y for x, y in zip(budgets[key], amount)]
        end.append(amount)
    for key, balance in budgets.items():
        require(all(abs(x) <= max(1e-12, 1e-9 * y) for x, y in zip(balance, scale[key])), f"unbalanced event {key}")
    errors = []
    for label, values in (("initial_kg", start), ("final_kg", end)):
        totals = list(map(math.fsum, zip(*values)))
        for symbol, kg in zip(names, totals[3:]):
            expected = data["elements"][symbol][label]
            require(math.isclose(kg, expected, rel_tol=1e-10), symbol)
            errors.append(abs(kg - expected) / kg if kg else 0)
    for name in names:
        row = data["elements"][name]
        require(math.isclose(row["initial_kg"], row["final_kg"], rel_tol=1e-10), name)
    partial = sum(x["coverage"] < 1 - 1e-10 for x in data["elements"].values())
    print(len(data["parcels"]), "parcels,", len(data["events"]), "events,",
          partial, "partial elements, maximum relative error", max(errors))


def main():
    Path("Workspace").mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir="Workspace") as directory:
        output = Path(directory) / "audit.json"
        patch = Path(directory) / "initial.json"
        patch.write_text('{"steps":0}', encoding="utf-8")
        command = [sys.argv[1], "--config", "Data/example.json", "--output", str(output)]
        subprocess.run(command + ["--override", str(patch)], check=True)
        initial = json.loads(output.read_bytes())
        subprocess.run(command, check=True)
        first = output.read_bytes()
        audit(initial, json.loads(first))
        subprocess.run(command, check=True)
        require(first == output.read_bytes(), "unstable replay")


if __name__ == "__main__":
    main()
