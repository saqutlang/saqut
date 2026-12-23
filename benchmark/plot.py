"""The charts of RESULTS.md. Called by run.py; needs matplotlib."""
import math
import os

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

# One fixed color per language in every chart. saQut v2 stands out; v1 is the same hue, lighter.
COLOR = {"cpp": "#5f6b7a", "rust": "#c2571a", "go": "#0b8f8c", "java": "#b8860b",
         "v2": "#2457d6", "v1": "#7f9fee", "v1vm": "#c3d0f7"}
INK, MUTED, GRID = "#1f2430", "#5b6472", "#e3e6eb"
plt.rcParams.update({"font.family": "DejaVu Sans", "font.size": 10, "text.color": INK, "axes.labelcolor": MUTED,
                     "xtick.color": MUTED, "ytick.color": INK, "axes.edgecolor": GRID, "svg.fonttype": "none",
                     "svg.hashsalt": "saqut"})


def clean(ax):
    for side in ("top", "right", "left"):
        ax.spines[side].set_visible(False)
    ax.tick_params(length=0)
    ax.set_axisbelow(True)
    ax.xaxis.grid(True, color=GRID, linewidth=0.8)


def short(v):
    return f"{v:.0f}" if v >= 100 else f"{v:.1f}" if v >= 10 else f"{v:.2f}"


def save(fig, folder, name):
    fig.savefig(os.path.join(folder, name), facecolor="white", bbox_inches="tight", metadata={"Date": None})
    plt.close(fig)


def bars(ax, labels, values, colors, unit=""):
    ax.barh(range(len(values)), values, color=colors, height=0.68)
    ax.set_yticks(range(len(values)), labels)
    ax.invert_yaxis()
    for i, v in enumerate(values):
        ax.annotate(short(v) + unit, (v, i), xytext=(5, 0), textcoords="offset points", va="center", fontsize=9)
    clean(ax)


def draw(s, algorithms, langs, names, geomean, folder):
    os.makedirs(folder, exist_ok=True)
    ratio = lambda a, l, key="steady", base="cpp": s[a][l][key] / s[a][base][key]
    have = lambda l, base="cpp": [a for a in algorithms if l in s[a] and base in s[a]]

    # overall: geometric mean against C++ (log scale: the VM is far away)
    order = sorted((l for l in langs if have(l)), key=lambda l: geomean([ratio(a, l) for a in have(l)]))
    if order:
        values = [geomean([ratio(a, l) for a in have(l)]) for l in order]
        fig, ax = plt.subplots(figsize=(8, 0.5 * len(order) + 1.2))
        bars(ax, [names[l] for l in order], values, [COLOR[l] for l in order], "x")
        ax.set_xscale("log")
        ax.set_xlim(0.5, max(values) * 2)
        ax.set_xlabel("C++'a oran, geometrik ortalama (log ölçek, kısa çubuk daha hızlı)")
        ax.set_title("Genel sonuç", loc="left", fontweight="bold")
        save(fig, folder, "overall.svg")

    # one small panel per algorithm, without the VM so that the others stay readable
    shown = [l for l in langs if l != "v1vm"]
    columns = 2
    rows = math.ceil(len(algorithms) / columns)
    fig, axes = plt.subplots(rows, columns, figsize=(11, rows * 2.1), squeeze=False)
    for ax, a in zip(axes.flat, algorithms):
        present = [l for l in shown if l in s[a] and "cpp" in s[a]]
        values = [ratio(a, l) for l in present]
        bars(ax, [names[l] for l in present], values, [COLOR[l] for l in present], "x")
        if values:
            ax.set_xlim(0, max(values) * 1.18)
        ax.set_title(a, loc="left", fontweight="bold", fontsize=10)
    for ax in list(axes.flat)[len(algorithms):]:
        ax.axis("off")
    fig.suptitle("Kararlı süre, C++'a oran (kısa çubuk daha hızlı; her panelin ölçeği ayrı)", x=0.01, ha="left")
    fig.tight_layout()
    save(fig, folder, "ratio.svg")

    # how many times faster v2 is than the v1 JIT
    both = sorted((a for a in algorithms if "v1" in s[a] and "v2" in s[a]), key=lambda a: -ratio(a, "v1", base="v2"))
    if both:
        fig, ax = plt.subplots(figsize=(8, 0.42 * len(both) + 1.2))
        values = [ratio(a, "v1", base="v2") for a in both]
        bars(ax, both, values, COLOR["v2"], "x")
        ax.set_xlim(0, max(values) * 1.12)
        ax.set_xlabel("v1 JIT süresi / v2 süresi")
        ax.set_title("saQut v2, v1 JIT'ten kaç kat hızlı", loc="left", fontweight="bold")
        save(fig, folder, "v1-v2.svg")

    # peak memory of the memory-heavy programs
    heavy = [a for a in ("sieve", "mergesort", "hashmap", "binarytrees") if a in algorithms]
    if heavy:
        fig, axes = plt.subplots(1, len(heavy), figsize=(3.1 * len(heavy), 2.8), squeeze=False, sharey=True)
        for i, (ax, a) in enumerate(zip(axes.flat, heavy)):
            present = [l for l in shown if l in s[a]]
            values = [s[a][l]["rss"] for l in present]
            bars(ax, [names[l] for l in present], values, [COLOR[l] for l in present])
            ax.set_xlim(0, max(values) * 1.25)
            ax.set_title(a, loc="left", fontweight="bold", fontsize=10)
        axes.flat[0].invert_yaxis() if len(heavy) % 2 == 0 else None
        fig.suptitle("En yüksek bellek (MB)", x=0.01, ha="left")
        fig.tight_layout()
        save(fig, folder, "memory.svg")
