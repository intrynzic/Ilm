"""
Plot the results of the ilm::Ref vs std::shared_ptr benchmark.

    uv run python plot.py <results-dir> [--out plots] [--format png] [--dpi 150] [--show]

Reads   <results-dir>/timings.csv, memory.csv, meta.json   (written by ref_bench)
Writes  one figure per benchmark family into --out (default: <results-dir>/plots)
"""

import argparse
import json
import sys
from pathlib import Path

import matplotlib
import matplotlib.ticker
import numpy as np
import pandas as pd

# ---------------------------------------------------------------------------
# Styling
# ---------------------------------------------------------------------------
IMPL_ORDER = ["std_make_shared", "std_shared_new", "ilm_CreateRef", "ilm_Ref_new", "ilm_intr_Ref"]
IMPL_LABEL = {
    "std_make_shared": "std::make_shared",
    "std_shared_new": "std::shared_ptr(new T)",
    "ilm_CreateRef": "ilm::CreateRef",
    "ilm_Ref_new": "ilm::Ref(new T)",
    "ilm_intr_Ref": "ilm::intr::CreateRef",
}
IMPL_COLOR = {
    "std_make_shared": "#4C78A8",
    "std_shared_new": "#F58518",
    "ilm_CreateRef": "#7605F7",
    "ilm_Ref_new": "#FF062B",
    "ilm_intr_Ref": "#63F403",
}
IMPL_MARKER = {
    "std_make_shared": "o",
    "std_shared_new": "s",
    "ilm_CreateRef": "^",
    "ilm_Ref_new": "D",
    "ilm_intr_Ref": "v",
}

BENCH_TITLE = {
    "create_destroy": "Create + destroy one object",
    "create_batch": "Create a batch of 4096 objects, then destroy them (per object)",
    "copy_destroy": "Copy-construct + destroy a handle",
    "copy_assign": "Copy-assign onto a handle that owns another object",
    "move_roundtrip": "Move-construct + move-assign",
    "deref": "operator-> + read",
    "upcast_copy": "Copy with implicit Derived -> Base conversion",
    "weak_create": "Create a weak handle from a strong one",
    "weak_lock": "Lock a weak handle (object alive)",
    "weak_lock_expired": "Lock a weak handle (object already destroyed)",
    "container_copy": "Copy a vector of handles (per element)",
    "container_iterate": "Iterate a shuffled vector of handles and read pointees (per element)",
    "contended_copy": "All threads copy + destroy handles to the same object",
}

PARAM_LABEL = {
    "object_size": "Object size (bytes)",
    "container_size": "Number of elements",
    "threads": "Threads",
}


def label(impl):
    return IMPL_LABEL.get(impl, impl)


def ordered_impls(present):
    known = [i for i in IMPL_ORDER if i in present]
    return known + sorted(i for i in present if i not in IMPL_ORDER)


# ---------------------------------------------------------------------------
# Data
# ---------------------------------------------------------------------------
def summarize(df, value="ns_per_op"):
    """Median plus interquartile range and min/max per (benchmark, impl, param)."""
    g = df.groupby(["benchmark", "impl", "param_name", "param"])[value]
    out = g.agg(
        median="median",
        q25=lambda x: x.quantile(0.25),
        q75=lambda x: x.quantile(0.75),
        lo="min",
        hi="max",
        n="count",
    ).reset_index()
    return out


def footer_text(meta):
    if not meta:
        return ""
    bits = [
        meta.get("compiler", ""),
        f"{meta.get('hardware_threads', '?')} hw threads",
        meta.get("os", ""),
    ]
    if not meta.get("ndebug", True):
        bits.append("NOT OPTIMIZED (no NDEBUG)")
    if meta.get("single_thread_fast_path_allowed"):
        bits.append("std single-thread fast path ALLOWED")
    bits.append(f"{meta.get('repeats', '?')} repeats, median + IQR")
    return " | ".join(b for b in bits if b)


def finish(fig, meta, path, show):
    ft = footer_text(meta)
    if ft:
        fig.text(0.01, 0.005, ft, fontsize=7, alpha=0.6, ha="left", va="bottom")
    fig.tight_layout(rect=(0, 0.02, 1, 1))
    fig.savefig(path)
    print(f"wrote {path}")
    if show:
        import matplotlib.pyplot as plt

        plt.show()
    import matplotlib.pyplot as plt

    plt.close(fig)


# ---------------------------------------------------------------------------
# Plots
# ---------------------------------------------------------------------------
BASELINE = "std_make_shared"


def draw_series(ax, s, column="median", band=True):
    """Lines with hollow markers of decreasing size, so coincident points stay visible."""
    impls = ordered_impls(s.impl.unique())
    for k, impl in enumerate(impls):
        d = s[s.impl == impl].sort_values("param")
        ax.plot(
            d.param,
            d[column],
            marker=IMPL_MARKER.get(impl, "o"),
            markersize=13 - 2 * k,
            markerfacecolor="none",
            markeredgewidth=1.8,
            linewidth=1.3,
            color=IMPL_COLOR.get(impl),
            label=label(impl),
        )
        if band:
            ax.fill_between(
                d.param, d.q25, d.q75, color=IMPL_COLOR.get(impl), alpha=0.12, linewidth=0
            )


def style_axis(ax, params, ylabel, title, logy=False):
    ax.set_xscale("log", base=2)
    ax.set_xticks(params)
    ax.set_xticklabels([f"{int(p):,}" for p in params])
    ax.xaxis.set_minor_locator(matplotlib.ticker.NullLocator())
    if logy:
        ax.set_yscale("log")
        # Plain numbers (20, 50, 100) instead of powers of ten.
        ax.yaxis.set_major_locator(
            matplotlib.ticker.LogLocator(subs=(1.0, 1.5, 2.0, 3.0, 4.0, 5.0, 6.0, 8.0))
        )
        ax.yaxis.set_major_formatter(matplotlib.ticker.FuncFormatter(lambda v, _: f"{v:g}"))
        ax.yaxis.set_minor_formatter(matplotlib.ticker.NullFormatter())
    ax.set_ylabel(ylabel)
    ax.set_title(title)
    ax.grid(True, which="both", alpha=0.25)


def draw_relative(ax, s, params):
    base = s[s.impl == BASELINE].set_index("param")["median"]
    rel = s.assign(ratio=s["median"] / s.param.map(base))
    draw_series(ax, rel, column="ratio", band=False)
    ax.axhline(1.0, color="black", linewidth=0.8, alpha=0.5)
    style_axis(ax, params, f"Time / {label(BASELINE)}", "Relative (below 1 = faster)")


def line_plot(summary, bench, outdir, fmt, meta, show):
    import matplotlib.pyplot as plt

    s = summary[summary.benchmark == bench]
    if s.empty:
        return
    pname = s.param_name.iloc[0]
    params = sorted(s.param.unique())

    fig, (top, bottom) = plt.subplots(2, 1, figsize=(10, 9), sharex=True)
    draw_series(top, s)
    style_axis(
        top, params, "Time per operation (ns, log)", BENCH_TITLE.get(bench, bench), logy=True
    )
    draw_relative(bottom, s, params)
    bottom.set_xlabel(PARAM_LABEL.get(pname, pname))
    top.legend(fontsize=8, ncol=2)
    finish(fig, meta, outdir / f"{bench}.{fmt}", show)


def scalar_bars(df, outdir, fmt, meta, show):
    """One grouped bar chart for all benchmarks that have no parameter."""
    import matplotlib.pyplot as plt

    d = df[df.param_name == "none"]
    if d.empty:
        return
    s = summarize(d)
    benches = [b for b in BENCH_TITLE if b in set(s.benchmark)]
    impls = ordered_impls(s.impl.unique())
    x = np.arange(len(benches))
    width = 0.8 / max(1, len(impls))

    fig, ax = plt.subplots(figsize=(max(8, 1.3 * len(benches)), 5.5))
    for k, impl in enumerate(impls):
        med, err_lo, err_hi = [], [], []
        for b in benches:
            r = s[(s.benchmark == b) & (s.impl == impl)]
            if r.empty:
                med.append(np.nan)
                err_lo.append(0)
                err_hi.append(0)
                continue
            r = r.iloc[0]
            med.append(r["median"])
            err_lo.append(r["median"] - r.q25)
            err_hi.append(r.q75 - r["median"])
        ax.bar(
            x + (k - (len(impls) - 1) / 2) * width,
            med,
            width,
            yerr=[err_lo, err_hi],
            capsize=2,
            color=IMPL_COLOR.get(impl),
            label=label(impl),
        )

    ax.set_xticks(x)
    ax.set_xticklabels([b.replace("_", "\n") for b in benches], fontsize=8)
    ax.set_ylabel("Time per operation (ns, log scale)")
    ax.set_yscale("log")
    ax.set_title("Per-operation cost of common handle operations (lower is better)")
    ax.grid(True, axis="y", which="both", alpha=0.25)
    ax.legend(loc="upper right")
    finish(fig, meta, outdir / f"handle_operations.{fmt}", show)


def contended(df, summary, outdir, fmt, meta, show):
    import matplotlib.pyplot as plt

    d = df[df.benchmark == "contended_copy"].copy()
    if d.empty:
        return
    # Total copy+destroy ops/s across all threads, in millions
    d["throughput_mops"] = d.threads / d.ns_per_op * 1e3
    lat = summary[summary.benchmark == "contended_copy"]
    thr = summarize(d, "throughput_mops")
    params = sorted(lat.param.unique())

    fig, axes = plt.subplots(3, 1, figsize=(10, 12), sharex=True)
    draw_series(axes[0], lat)
    style_axis(
        axes[0], params, "Latency (ns, log)", "Per-thread latency (lower is better)", logy=True
    )
    draw_series(axes[1], thr)
    style_axis(
        axes[1],
        params,
        "Million copies/s (log)",
        "Aggregate throughput (higher is better)",
        logy=True,
    )
    draw_relative(axes[2], lat, params)
    axes[2].set_xlabel("Threads")
    axes[0].legend(fontsize=8)
    fig.suptitle(BENCH_TITLE["contended_copy"])
    finish(fig, meta, outdir / f"contended_copy.{fmt}", show)


def relative(summary, outdir, fmt, meta, show):
    """
    Ratio of std median / ilm median for every benchmark point, one panel per ilm impl.
    > 1 means ilm is faster.
    """
    import matplotlib.pyplot as plt

    ilm_impls = [
        i for i in ("ilm_CreateRef", "ilm_Ref_new", "ilm_intr_Ref") if i in set(summary.impl)
    ]
    bases = ("std_make_shared", "std_shared_new")
    if not ilm_impls:
        return

    bench_rank = {b: i for i, b in enumerate(BENCH_TITLE)}
    groups = sorted(
        summary.groupby(["benchmark", "param_name", "param"], sort=False),
        key=lambda kv: (bench_rank.get(kv[0][0], 999), kv[0][2]),
    )

    rows = []
    for (bench, pname, param), g in groups:
        m = g.set_index("impl")["median"]
        name = bench if pname == "none" else f"{bench} [{pname}={int(param)}]"
        for impl in ilm_impls:
            for base in bases:
                if impl in m and base in m and m[impl] > 0:
                    rows.append(
                        {"name": name, "impl": impl, "baseline": base, "ratio": m[base] / m[impl]}
                    )
    r = pd.DataFrame(rows)
    if r.empty:
        return

    names = list(dict.fromkeys(r.name))
    y = np.arange(len(names))
    height = 0.4

    fig, axes = plt.subplots(
        1,
        len(ilm_impls),
        figsize=(8 * len(ilm_impls), max(5, 0.32 * len(names) + 1.5)),
        sharex=True,
        sharey=True,
        squeeze=False,
    )
    lo, hi = r.ratio.min(), r.ratio.max()
    candidates = [0.1, 0.2, 0.33, 0.5, 0.75, 1, 1.5, 2, 3, 4, 6, 8, 10, 20]
    ticks = [t for t in candidates if lo / 1.3 <= t <= hi * 1.3] or [1]

    for ax, impl in zip(axes[0], ilm_impls):
        for k, base in enumerate(bases):
            sel = r[(r.impl == impl) & (r.baseline == base)]
            vals = sel.set_index("name").ratio.reindex(names).to_numpy()
            ax.barh(
                y + (k - 0.5) * height,
                vals - 1.0,
                height,
                left=1.0,
                color=IMPL_COLOR[base],
                label=f"vs {label(base)}",
            )
        ax.axvline(1.0, color="black", linewidth=1)
        ax.set_xscale("log")
        ax.set_xticks(ticks)
        ax.xaxis.set_major_formatter(matplotlib.ticker.FuncFormatter(lambda v, _: f"{v:g}x"))
        ax.xaxis.set_minor_formatter(matplotlib.ticker.NullFormatter())
        ax.set_title(label(impl))
        ax.set_xlabel("std time / ilm time (right of 1x: ilm faster)")
        ax.grid(True, axis="x", which="both", alpha=0.25)

    axes[0, 0].set_yticks(y)
    axes[0, 0].set_yticklabels(names, fontsize=8)
    axes[0, 0].invert_yaxis()
    axes[0, 0].legend(loc="best")
    fig.suptitle("ilm::Ref relative to std::shared_ptr")
    finish(fig, meta, outdir / f"relative_speedup.{fmt}", show)


def memory(mem, outdir, fmt, meta, show):
    import matplotlib.pyplot as plt

    if mem is None or mem.empty:
        return

    impls = ordered_impls(mem.impl.unique())
    has_usable = mem.bytes_usable.notna().any()
    bytes_col = "bytes_usable" if has_usable else "bytes_requested"
    bytes_name = "allocator-usable bytes" if has_usable else "requested bytes"

    fig, axes = plt.subplots(1, 3, figsize=(15, 4.8))

    # Handle size and allocation count
    first = mem[mem.object_size == mem.object_size.min()].set_index("impl")
    x = np.arange(len(impls))
    axes[0].bar(
        x, [first.loc[i, "sizeof_ptr"] for i in impls], color=[IMPL_COLOR.get(i) for i in impls]
    )
    axes[0].set_xticks(x)
    axes[0].set_xticklabels([label(i) for i in impls], rotation=25, ha="right", fontsize=8)
    axes[0].set_ylabel("sizeof(handle) in bytes")
    axes[0].set_title("Handle size")
    for xi, i in zip(x, impls):
        axes[0].text(
            xi,
            first.loc[i, "sizeof_ptr"],
            f"{int(first.loc[i, 'sizeof_ptr'])}",
            ha="center",
            va="bottom",
        )

    axes[1].bar(
        x, [first.loc[i, "allocations"] for i in impls], color=[IMPL_COLOR.get(i) for i in impls]
    )
    axes[1].set_xticks(x)
    axes[1].set_xticklabels([label(i) for i in impls], rotation=25, ha="right", fontsize=8)
    axes[1].set_ylabel("Heap allocations per object")
    axes[1].set_title("Allocations to create one object")
    axes[1].set_ylim(0, mem.allocations.max() + 1)
    for xi, i in zip(x, impls):
        axes[1].text(
            xi,
            first.loc[i, "allocations"],
            f"{int(first.loc[i, 'allocations'])}",
            ha="center",
            va="bottom",
        )

    # Overhead vs object size
    for impl in impls:
        d = mem[mem.impl == impl].sort_values("object_size")
        axes[2].plot(
            d.object_size,
            d[bytes_col] - d.object_size,
            linestyle="--" if impl in ("std_shared_new", "ilm_Ref_new") else "-",
            color=IMPL_COLOR.get(impl),
            label=label(impl),
        )
    axes[2].set_xscale("log", base=2)
    axes[2].set_xlabel("Object size (bytes)")
    axes[2].set_ylabel(f"Overhead per object ({bytes_name} - object size)")
    axes[2].set_title("Per-object memory overhead (control block + allocator)")
    axes[2].grid(True, which="both", alpha=0.25)
    axes[2].legend()

    finish(fig, meta, outdir / f"memory.{fmt}", show)


# ---------------------------------------------------------------------------
def main():
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    ap.add_argument("results_dir", type=Path)
    ap.add_argument(
        "--out", type=Path, default=None, help="output directory (default: <results_dir>/plots)"
    )
    ap.add_argument("--format", default="png", choices=["png", "svg", "pdf"])
    ap.add_argument("--dpi", type=int, default=150)
    ap.add_argument("--show", action="store_true", help="also open interactive windows")
    args = ap.parse_args()

    if not args.show:
        matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    plt.rcParams.update(
        {
            "figure.dpi": 100,
            "savefig.dpi": args.dpi,
            "axes.spines.top": False,
            "axes.spines.right": False,
        }
    )

    timings = args.results_dir / "timings.csv"
    if not timings.exists():
        sys.exit(f"{timings} not found. Run ref_bench first.")

    df = pd.read_csv(timings)
    mem_path = args.results_dir / "memory.csv"
    mem = pd.read_csv(mem_path) if mem_path.exists() else None
    meta_path = args.results_dir / "meta.json"
    meta = json.loads(meta_path.read_text()) if meta_path.exists() else {}

    out = args.out or (args.results_dir / "plots")
    out.mkdir(parents=True, exist_ok=True)

    summary = summarize(df)

    scalar_bars(df, out, args.format, meta, args.show)
    for bench in ("create_destroy", "create_batch"):
        line_plot(summary, bench, out, args.format, meta, args.show)
    for bench in ("container_copy", "container_iterate"):
        line_plot(summary, bench, out, args.format, meta, args.show)
    contended(df, summary, out, args.format, meta, args.show)
    relative(summary, out, args.format, meta, args.show)
    memory(mem, out, args.format, meta, args.show)


if __name__ == "__main__":
    main()
