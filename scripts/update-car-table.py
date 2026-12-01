"""Converts forza-car-db's fh5/cars.json into the table bundled with the mod.

    python -I scripts/update-car-table.py <downloaded cars.json> <commit> bridge/data/cars.json

Source: https://github.com/gradbradice/forza-car-db (MIT, see
LICENSES/forza-car-db-MIT.txt). Download fh5/cars.json from there first.
"""
import json
import sys


def main(source_path, commit, target_path):
    with open(source_path, encoding="utf-8-sig") as handle:
        cars = json.load(handle)
    rows = []
    for car in sorted(cars, key=lambda c: c["id"]):
        row = {
            "id": int(car["id"]),
            "year": int(car["year"]),
            "make": str(car["manufacturer"]),
            "model": str(car["name"]),
            "type": str(car.get("car-type") or ""),
        }
        rows.append("    " + json.dumps(row, ensure_ascii=False, separators=(",", ":")))
    header = {
        "source": "https://github.com/gradbradice/forza-car-db (fh5/cars.json)",
        "commit": commit,
        "license": "MIT, Copyright (c) 2026 bradice. See licenses/forza-car-db-MIT.txt",
    }
    lines = ["{"]
    lines += [f"  {json.dumps(k)}: {json.dumps(v)}," for k, v in header.items()]
    lines += ['  "cars": [', ",\n".join(rows), "  ]", "}"]
    with open(target_path, "w", encoding="utf-8", newline="\n") as handle:
        handle.write("\n".join(lines) + "\n")
    print(f"{len(rows)} cars written to {target_path}")


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(*sys.argv[1:])
