#!/usr/bin/env python3
"""Perft speed comparison: MyChessBot vs Stockfish.

Benchmarks the four reference positions from Gigantua's own perft driver;
FENs are extracted directly from C:/dev/Gigantua/Gigantua/Gigantua.cpp at run
time (no transcription risk) and validated with python-chess when available.

Methodology (identical for both engines):
  * fresh process spawn per measured run, cold start included
  * wall clock = process creation -> "Nodes searched" line read back
    (same output contract as perft_vs_stockfish.py; divide lines are part of
     the standard invocation and their cost is included)
  * best-of-N times reported; N = --iterations (+1 warmup run, discarded)
  * node counts cross-checked across every run of both engines

Usage:
  python tools/perft_bench.py [--mine EXE] [--stockfish EXE]
                              [--warmup N] [--iterations N]
"""
import argparse
import math
import pathlib
import re
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent  # project root (MyChessBot)
GIGANTUA_CPP = r"C:/dev/Gigantua/Gigantua/Gigantua.cpp"
NODES_RE = re.compile(r"Nodes searched\s*:\s*(\d+)", re.I)  # same contract as perft_vs_stockfish.py

# (label, variable name in Gigantua.cpp, depth). Depths chosen so each run is a
# few seconds to ~30 s: node counts are startpos d6=119M, kiwi d5=194M,
# midgame d5=164M, endgame d6=849M (d6 values for the others are 7-8B).
BENCH = [
    ("startpos", "def",     6),
    ("kiwi",     "kiwi",    5),
    ("midgame",  "midgame", 5),
    ("endgame",  "endgame", 6),
]

RUN_TIMEOUT_S = 900


def extract_fens():
    src = None
    for enc in ("utf-8-sig", "utf-16", "latin-1"):
        try:
            with open(GIGANTUA_CPP, encoding=enc) as f:
                src = f.read()
            break
        except (UnicodeDecodeError, UnicodeError):
            continue
    if src is None:
        sys.exit(f"cannot decode {GIGANTUA_CPP}")
    out = {}
    for _, var, _ in BENCH:
        m = re.search(r'string_view\s+' + var + r'\s*=\s*"([^"]*)"', src)
        if not m:
            sys.exit(f"could not extract string_view {var} from Gigantua.cpp")
        out[var] = m.group(1).strip()
    return out


def validate_fens(fens):
    try:
        import chess
    except ImportError:
        print("note: python-chess not available, skipping FEN validation\n")
        return
    for var in fens:
        chess.Board(fens[var])  # raises on illegal FEN


def run_mine(mine_exe, fen, depth):
    """Wall-clock a fresh MyChessBot perft invocation. Returns (seconds, nodes)."""
    t0 = time.perf_counter()
    p = subprocess.Popen(
        [mine_exe, "perft", str(depth), fen],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    try:
        out, _ = p.communicate(timeout=RUN_TIMEOUT_S)
    except subprocess.TimeoutExpired:
        p.kill()
        raise
    dt = time.perf_counter() - t0
    if p.returncode != 0:
        raise RuntimeError(f"MyChessBot failed ({p.returncode}):\n{out[-2000:]}")
    m = NODES_RE.search(out)
    if not m:
        raise RuntimeError("MyChessBot output missing 'Nodes searched':\n" + out[-2000:])
    return dt, int(m.group(1))


def run_sf(sf_exe, fen, depth):
    """Wall-clock a fresh Stockfish UCI perft invocation. Returns (seconds, nodes)."""
    t0 = time.perf_counter()
    p = subprocess.Popen(
        [sf_exe], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT, text=True)
    try:
        p.stdin.write(f"uci\nisready\nposition fen {fen}\ngo perft {depth}\n")
        p.stdin.flush()
        buf = []
        while True:
            line = p.stdout.readline()
            if not line:  # EOF before result -> engine died
                raise RuntimeError("Stockfish exited early:\n" + "\n".join(buf[-40:]))
            buf.append(line)
            m = NODES_RE.search(line)
            if m:
                dt = time.perf_counter() - t0
                return dt, int(m.group(1))
    except subprocess.TimeoutExpired:
        p.kill()
        raise


def bench_one(runner, exe, fen, depth, warmup, iters):
    """Returns (best_time_s, all_times, node_count)."""
    for _ in range(warmup):
        runner(exe, fen, depth)  # discarded: cold cache / page faults
    times = []
    nodes = None
    for i in range(iters):
        dt, n = runner(exe, fen, depth)
        if nodes is not None and n != nodes:
            raise RuntimeError(f"node count changed between runs ({nodes} vs {n})")
        nodes = n
        times.append(dt)
    return min(times), times, nodes


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--mine", default=str(ROOT / "__build" / "MyChessBot.exe"))
    ap.add_argument("--stockfish", default=r"C:/dev/stockfish-windows-x86-64-universal.exe")
    ap.add_argument("--warmup", type=int, default=1)
    ap.add_argument("--iterations", type=int, default=2)
    args = ap.parse_args()

    fens = extract_fens()
    validate_fens(fens)

    print("Perft speed comparison (wall clock, fresh process per run)")
    print(f"  mine:      {args.mine}")
    print(f"  stockfish: {args.stockfish}")
    print(f"  runs:      {args.warmup} warmup + {args.iterations} measured each; best-of-N reported\n")

    rows = []
    for label, var, depth in BENCH:
        fen = fens[var]
        t_mine, times_mine, n1 = bench_one(run_mine, args.mine, fen, depth, args.warmup, args.iterations)
        print(f"{label} d{depth}: MyChessBot {n1:,} nodes  " +
              " ".join(f"{t:.2f}s" for t in times_mine))
        t_sf, times_sf, n2 = bench_one(run_sf, args.stockfish, fen, depth, args.warmup, args.iterations)
        agree = "[ok]" if n1 == n2 else f"[MISMATCH {n1:,} vs {n2:,}]"
        print(f"{label} d{depth}: Stockfish  {n2:,} nodes  " +
              " ".join(f"{t:.2f}s" for t in times_sf) + f"   node counts agree: {agree}\n")
        rows.append((label, depth, n1 if n1 == n2 else -1, t_mine, t_sf))

    # ---- summary table -------------------------------------------------
    print("-" * 78)
    hdr = (f"{'position':<9} {'depth':>5} {'nodes':>13}   "
           f"{'MyChessBot':>24}   {'Stockfish':>24}")
    print(hdr)
    ratios = []
    for label, depth, nodes, t_mine, t_sf in rows:
        r = t_mine / t_sf if t_sf > 0 else float("inf")
        ratios.append(r)
        mine_s = f"{t_mine:6.2f}s {nodes/t_mine/1e6:7.1f} Mn/s"
        sf_s = f"{t_sf:6.2f}s {nodes/t_sf/1e6:7.1f} Mn/s" if nodes > 0 else f"{t_sf:8.2f}s {'?':>14}"
        print(f"{label:<9} {depth:>5} {nodes:>13,}   {mine_s:>24}   {sf_s:>24}")
    geo = math.exp(sum(math.log(r) for r in ratios) / len(ratios)) if all(r > 0 for r in ratios) else float("nan")
    print("-" * 78)
    if math.isfinite(geo):
        if geo >= 1:
            print(f"Stockfish perft throughput is {geo:.2f}x MyChessBot (geomean of best-of-{args.iterations})")
        else:
            print(f"MyChessBot perft throughput is {1/geo:.2f}x Stockfish (geomean of best-of-{args.iterations})")


if __name__ == "__main__":
    main()
