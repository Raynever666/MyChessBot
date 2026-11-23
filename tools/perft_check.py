#!/usr/bin/env python3
"""Run MyChessBot perft against the Gigantua oracle (tools/oracle.txt).

Usage:
  python tools/perft_check.py [--max-depth N] [fen-substring ...]

For every oracle position, runs `MyChessBot.exe perft <d> "<fen>"` for each
depth d <= min(--max-depth, deepest known value), checks that the sum of the
divide lines equals the printed total (internal consistency) and compares the
total against the expected value. Exits non-zero on any mismatch.

Default max-depth is 3 so a full sweep stays fast; run targeted deeper passes
separately for startpos/KiwiPete etc.
"""
import argparse, pathlib, re, subprocess, sys

ROOT = pathlib.Path(__file__).resolve().parent.parent   # .../tmp/MyChessBot
EXE = ROOT / "__build" / "MyChessBot.exe"
ORACLE = pathlib.Path(__file__).parent / "oracle.txt"

DIVIDE_RE = re.compile(r"^\s*([a-h][1-8][a-h][1-8][qrbn]?)\s*:\s*(\d+)\s*$")
TOTAL_RE = re.compile(r"^Nodes searched\s*:\s*(\d+)\s*$", re.IGNORECASE)


def run_perft(fen: str, depth: int):
    p = subprocess.run([str(EXE), "perft", str(depth), fen],
                       capture_output=True, text=True, timeout=600)
    if p.returncode != 0:
        raise RuntimeError(f"exit {p.returncode}: {p.stderr.strip()}")
    divides, total = {}, None
    for line in (p.stdout + "\n").splitlines():
        m = DIVIDE_RE.match(line)
        if m:
            divides[m.group(1)] = int(m.group(2))
            continue
        m = TOTAL_RE.match(line.strip())
        if m:
            total = int(m.group(1))
    return divides, total


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--max-depth", type=int, default=3)
    ap.add_argument("filters", nargs="*", help="only positions whose FEN contains all given substrings")
    args = ap.parse_args()

    lines = [l for l in ORACLE.read_text(encoding="utf-8").splitlines() if l.strip()]
    fails, checks = 0, 0
    for line in lines:
        parts = [p.strip() for p in re.split(r";", " ".join(line.split()))]
        fen = parts[0]
        expected = {}
        for tok in parts[1:]:
            m = re.match(r"D(\d+)\s+(\d+)$", tok)
            if m:
                expected[int(m.group(1))] = int(m.group(2))
        if args.filters and not all(f in fen for f in args.filters):
            continue

        max_d = min(args.max_depth, max(expected)) if expected else 0
        pos_bad = False
        for d in range(1, max_d + 1):
            checks += 1
            try:
                divides, total = run_perft(fen, d)
            except (RuntimeError, subprocess.TimeoutExpired) as e:
                print(f"FAIL {fen[:40]}... d{d}: error {e}")
                fails += 1; pos_bad = True
                break
            problems = []
            if total is None:
                problems.append("no 'Nodes searched' line")
            elif sum(divides.values()) != total:
                problems.append(f"divide sum {sum(divides.values())} != printed total {total}")
            exp = expected.get(d)
            if exp is not None and total != exp:
                problems.append(f"got {total}, oracle says {exp}")
            if problems:
                print(f"FAIL {fen[:40]}... d{d}: " + "; ".join(problems))
                fails += 1; pos_bad = True
        if not pos_bad and checks:
            pass  # quiet on success

    print(f"{checks - fails}/{checks} perft checks passed")
    sys.exit(1 if fails else 0)


if __name__ == "__main__":
    main()
