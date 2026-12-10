"""The tables of comparison-results.md: the runs of a comparison folder, both versions, all rounds.

    python analyze.py RUNS

RUNS is a folder of run folders (home-server/comparison-2026-12/pass-b/comparison). A folder is named
<name>-<commit>-r<k>; the commit starting with 7 is rcspp-2 (v2), the other rcspp-1 (v1). It checks that
every run of a case agrees on status, iterations, columns and LP value, then prints, for each case, the
median, min and max of solve_seconds of each version, the rule max(5 %, 0.25 s) on the medians, and the
medians of the parts of the time, of the time outside the library call, of the peak memory and of the load.
"""

import json, re, sys
from collections import defaultdict
from pathlib import Path
from statistics import median

root = Path(sys.argv[1])
pat = re.compile(r"(.*)-([0-9a-f]{9})-(r\d+)")
runs = defaultdict(lambda: defaultdict(dict))   # case -> version -> round -> (result, metadata)
for f in sorted(root.iterdir()):
    case, commit, rnd = pat.fullmatch(f.name).groups()
    v = "v2" if commit.startswith("7") else "v1"
    runs[case][v][rnd] = (json.loads((f / "result.json").read_text()), json.loads((f / "metadata.json").read_text()))

def short(c): return c.replace("instance-", "").replace("__pricing-", " ")
# 1 equality
bad = 0
for case, d in runs.items():
    keys = {(r["iterations"], r["columns"], round(r["objective"], 6), r["status"]) for v in d.values() for r, _ in v.values()}
    if len(keys) != 1: bad += 1; print("DIFFERENT", case, keys)
    digs = {m["config_digest"] for v in d.values() for _, m in v.values()}
    if len(digs) != 1: print("digest differs", case)
print("cases with any difference in status/iterations/columns/objective over the 10 runs:", bad)

def s(d, v, k, src=0): return [d[v][r][src][k] for r in sorted(d[v])]
print()
print("case | its | cols | v1 med [min-max] | v2 med [min-max] | v2/v1 | diff s | rule | paired v2<v1 | spread% v1/v2")
rows = []
for case, d in sorted(runs.items(), key=lambda kv: median(s(kv[1], 'v1', 'solve_seconds'))):
    a, b = s(d, "v1", "solve_seconds"), s(d, "v2", "solve_seconds")
    ma, mb = median(a), median(b)
    diff = mb - ma
    ok = abs(diff) <= max(0.05 * ma, 0.25)
    paired = sum(1 for x, y in zip(a, b) if y < x)
    r0 = d["v1"]["r1"][0]
    sp = lambda l: 100 * (max(l) - min(l)) / median(l)
    rows.append(case)
    print(f"{short(case):22} | {r0['iterations']:3} | {r0['columns']:5} | {ma:7.2f} [{min(a):.2f}-{max(a):.2f}] | {mb:7.2f} [{min(b):.2f}-{max(b):.2f}] | {mb/ma:5.3f} | {diff:+6.2f} | {'ok' if ok else 'OUT'} | {paired}/5 | {sp(a):.1f}/{sp(b):.1f}")

print()
print("medians of the parts (v1 / v2), seconds; call, wall-call; peak MB; load")
for case in rows:
    d = runs[case]
    f = lambda k, src=0: f"{median(s(d,'v1',k,src)):.3f}/{median(s(d,'v2',k,src)):.3f}"
    out = lambda v: median([d[v][r][1]['wall_seconds'] - d[v][r][1]['call_seconds'] for r in d[v]])
    mem = lambda v: median(s(d, v, 'process_peak_memory_bytes')) / 1e6
    load = lambda v: median([d[v][r][1]['load']['other_processor_percent_mean'] for r in d[v]])
    print(f"{short(case):22} master {f('master_seconds')} search {f('search_seconds')} add {f('column_add_seconds')} ovh {f('overhead_seconds')} | wall-call {out('v1'):.2f}/{out('v2'):.2f} | MB {mem('v1'):.0f}/{mem('v2'):.0f} | load% {load('v1'):.1f}/{load('v2'):.1f}")
