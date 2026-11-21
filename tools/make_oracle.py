#!/usr/bin/env python3
"""Extract perft oracles from Gigantua's Chess_Test.hpp into tools/oracle.txt.

Each line of oracle.txt is one position in the original format (minus the C++
wrapper):  <fen> ;D1 <n> ;D2 <n> ...
The parser tolerates missing spaces around ';' as seen in the last entry.
"""
import re, pathlib

src = pathlib.Path(r"C:/dev/Gigantua/Gigantua/Chess_Test.hpp").read_text(encoding="utf-8")
entries = re.findall(r'std::string\("([^"]+)"\)', src)
out = []
for e in entries:
    # normalize whitespace around ';' so the checker can split safely
    norm = " ".join(e.split())          # collapse all runs of whitespace to one space
    parts = [p.strip() for p in re.split(r";", norm)]
    fen = parts[0].strip()
    vals = []
    for tok in parts[1:]:
        m = re.match(r"D(\d+)\s+(\d+)$", tok)
        if not m:
            raise SystemExit(f"unparseable token {tok!r} in entry {e[:40]!r}")
        vals.append((int(m.group(1)), int(m.group(2))))
    line = f"{fen} ;" + " ;".join(f"D{d} {v}" for d, v in sorted(vals))
    out.append(line)

dst = pathlib.Path(__file__).parent / "oracle.txt"
dst.write_text("\n".join(out) + "\n", encoding="utf-8")
print(f"wrote {len(out)} positions to {dst}")
