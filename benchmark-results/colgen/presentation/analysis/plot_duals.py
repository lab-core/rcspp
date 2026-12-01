"""Slide figure: the duals a run priced, iteration after iteration, from a dual file."""
import json, sys
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

path, out, title = sys.argv[1], sys.argv[2], sys.argv[3]
data = json.load(open(path))
its = data["iterations"]
conv = set(data["convexity_rows"])
rows = [r for r in range(data["rows"]) if r not in conv and any(abs(it["duals"][r]) > 1e-9 for it in data["iterations"])]
d = np.array([[it["duals"][r] for r in rows] for it in its])  # iteration x customer
n = len(its)
fig, (a, b) = plt.subplots(2, 1, figsize=(9, 8), gridspec_kw={"height_ratios": [3, 2]})
lo, hi = min(0.0, d[-1].min()), 2 * d[-1].max()  # past 2x the final duals: clipped (big-M starts)
im = a.imshow(d.T, aspect="auto", cmap="viridis", vmin=lo, vmax=hi, origin="lower",
              extent=[0.5, n + 0.5, 0.5, len(rows) + 0.5])
a.set_ylabel("master row (customer)")
a.set_title(title)
fig.colorbar(im, ax=a, label="dual value (clipped at 2x the final max)", extend="max")
change = np.abs(np.diff(d, axis=0)).sum(axis=1)
b.semilogy(range(2, n + 1), change, marker="o", label="Σ |π(k) − π(k−1)|, customers")
b.set_xlabel("iteration")
b.set_ylabel("dual change")
b.grid(alpha=.3)
b.set_xlim(0.5, n + 0.5); a.set_xlim(0.5, n + 0.5)
b.legend()
fig.tight_layout()
fig.savefig(out, dpi=130)
print(n, "iterations,", len(rows), "customers")
