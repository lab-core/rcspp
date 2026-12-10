"""Writes the matrices of the rcspp-2 dataset (plans/colgen/runner-next.md, section 7).

    python make_matrices.py INSTANCES OUTPUT

INSTANCES is the folder of the Solomon files (external/rcspp-2/instances of the runner); OUTPUT is the
folder the matrix files go to. One matrix for each family (C1, C2, R1, R2, RC1, RC2): a family shares
the depot's closing time, so the half-way point of the bidirectional stage (half of it) and the bucket
width (about a thirtieth of it) are the family's. Run the matrices with the runner's make_runs.py.

Tier 1, the census: every instance file of the family (the full ones and the shorter ones, 5 to 75
customers), one configuration, the base. Later tiers are added here.

A shorter file whose bytes are those of the full instance is left out (C102_50.txt is C102.txt). A
shorter file is usually the first customers of the full instance; RC201_12.txt is not (it has another
capacity, 500, and other customers): it is another, small problem, and is kept.
"""

import re
import sys
from pathlib import Path

FAMILIES = ("C1", "C2", "R1", "R2", "RC1", "RC2")

# The bucket width: the half-way point over this many buckets, to a whole number.
BUCKETS = 30

HEADER = """\
# Tier 1 of the rcspp-2 dataset, the family {family}: the base configuration on each of its {count}
# instance files (the full ones and the shorter ones). The depot closes at {due:g}, so the bidirectional
# stage meets at {half:g} and its buckets are {width} wide (a thirtieth of that). Written by
# make_matrices.py; the matrix is the record of what was run. Generate its run files with
#   .venv-2/bin/python scripts/make_runs.py tier1-{family}.yaml --output generated/t1-{family}
#
# The base: a tabu stage, then the exact bidirectional search with buckets. Every exact stage returns at
# most 1000 columns a round: a bucket stage otherwise returns every negative path and the machine runs
# out of memory. A run is cut at 600 s by the library (status TimeLimit, what it did is recorded).
"""

BODY = """\
base:
  master: {{solver: highspy, threads: 1}}
  graph: {{ng_size: 8}}
  limits: {{timeout_s: 600}}
  record: {{iterations: [times, pricers, duals], log_frequency: 10}}

axes:
  instance: [{instances}]
  pricing.stages:
    base:
      - {{algorithm: tabu, max_solutions: 20, max_iterations: 1000}}
      - {{algorithm: simple, direction: bidirectional, bucket_width: {width}, bucket_resource_pos: 1,
         half_way_point: {half:g}, critical_resource_index: 1, max_solutions: 1000}}
"""


def depot_due_time(path):
    """The closing time of the depot of a Solomon file: the sixth number of its first customer line."""
    for line in path.read_text(encoding="utf-8").splitlines()[1:]:
        fields = line.split()

        if len(fields) == 7:
            try:
                numbers = [float(field) for field in fields]
            except ValueError:
                continue

            return numbers[5]

    raise ValueError(f"{path}: no customer line")


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)

    instances = Path(sys.argv[1])
    output = Path(sys.argv[2])
    output.mkdir(parents=True, exist_ok=True)
    total = 0

    for family in FAMILIES:
        pattern = re.compile(rf"{family}\d\d(_\d+)?")
        files = sorted(
            (
                path
                for path in instances.glob("*.txt")
                if pattern.fullmatch(path.stem)
            ),
            key=lambda path: (path.stem.split("_")[0], int(path.stem.partition("_")[2] or 100)),
        )
        full = {path.stem: path.read_bytes() for path in files if "_" not in path.stem}
        copies = [
            path
            for path in files
            if "_" in path.stem and path.read_bytes() == full.get(path.stem.partition("_")[0])
        ]

        for path in copies:
            print(f"{family}: {path.name} is a copy of {path.stem.partition('_')[0]}.txt, left out")

        files = [path for path in files if path not in copies]
        dues = {depot_due_time(path) for path in files}

        if len(dues) != 1:
            sys.exit(f"{family}: the depot closes at {sorted(dues)}, expected one time")

        due = dues.pop()
        half = due / 2
        width = round(half / BUCKETS)
        names = [path.stem for path in files]
        text = HEADER.format(family=family, count=len(names), due=due, half=half, width=width)
        text += BODY.format(instances=", ".join(names), width=width, half=half)
        (output / f"tier1-{family}.yaml").write_text(text, encoding="utf-8", newline="\n")
        total += len(names)
        print(f"{family}: {len(names)} files, closes at {due:g}, half-way {half:g}, width {width}")

    print(f"{total} runs in tier 1")


if __name__ == "__main__":
    main()
