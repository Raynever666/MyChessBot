#!/usr/bin/env python3
"""Generate magic bitboard tables for MyChessBot -> src/MagicTables.h.

Board convention (must match src/Bitboard.h): a1 = bit 0 ... h8 = bit 63,
sq = rank*8 + file, ranks bottom-up. Ray masks are built by walking actual
squares with bounds checks -- no shift tricks -- so the layout is explicit here.

Scheme: Stockfish's "fancy" magic bitboards (see init_magics in its
Bitboard.cpp). For each square s we find a magic m and tight shift
sh = 64 - popcount(mask) such that every subset of the blocker mask maps to an
index under ((occ & mask) * m >> sh); one attack table entry is stored per
(square, blocker configuration), with per-square offsets into flat tables.

Two Stockfish details matter a lot for search feasibility:
  * Board-edge squares are excluded from every mask (their occupancy bit can
    never change the first blocker of its ray -- it IS the last square). This
    keeps rook masks at k<=11 and bishop masks at k<=9, removes all bit-63
    masks, and is only valid because table entries include blocking squares.
  * Table entries list attacked squares INCLUDING the first blocker of each
    ray (Stockfish convention): quiet moves = atk & ~occ, captures = atk & enemy.

Candidate search replicates Stockfish's PRNG exactly (xorshift* with three-way
AND for sparse candidates) plus its top-byte gate popcount((m*mask)>>56)>=6,
and uses Stockfish's fixed per-rank seeds (a fresh PRNG is created from the
rank seed for every square, as in init_magics), so probe and full runs agree.
The tight shift always succeeds with these masks/seeds -- worst observed case
is ~30k gate-passing candidates; a suboptimal-shift fallback stage (region x2)
is kept only as a safety net against bugs.
Expected table sizes match Stockfish's committed tables exactly:
rook 102400 entries, bishop 5248.

Usage: python tools/make_magic.py            (deterministic output)
       python tools/make_magic.py --probe    (search all 128 masks, no table fill)
"""
import argparse
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "src" / "MagicTables.h"

M64P1 = 1 << 64
MASK63 = M64P1 - 1

# Direction order must match C++ detail::DF/DR in src/Attacks.h: N S E W NE NW SE SW
DF = [0, 0, +1, -1, +1, -1, +1, -1]
DR = [+1, -1, 0, 0, +1, +1, -1, -1]

BISHOP_DIRS = (4, 5, 6, 7)   # NE NW SE SW
ROOK_DIRS = (0, 1, 2, 3)     # N S E W

# Search budgets: number of gate-passing candidates verified per stage.
# Stage 0 hunts the tight shift; stage 1 accepts one extra region bit (x2).
# Stockfish itself runs this loop uncapped; with its rank seeds every square
# here solves in <30k attempts, so these are safety valves against bugs only.
B_OPT = 1 << 17              # observed worst: ~30k attempts (rook d1)
B_SUB = 4096                 # should never be needed with edge-excluded masks
DRAW_CAP = 1 << 22           # raw-draw safety valve per stage

RANK_BB = [0xFF << (r * 8) for r in range(8)]
FILE_BB = []
for _f in range(8):
    m = 0
    for _r in range(8):
        m |= 1 << (_r * 8 + _f)
    FILE_BB.append(m)


def sq(f, r):
    return r * 8 + f


def build_rays():
    """rays[d][s] = open ray from s in direction d, excluding the source square."""
    rays = [[0] * 64 for _ in range(8)]
    for d in range(8):
        for s in range(64):
            f, r = s & 7, s >> 3
            m = 0
            while True:
                nf, nr = f + DF[d], r + DR[d]
                if not (0 <= nf < 8 and 0 <= nr < 8):
                    break
                m |= 1 << sq(nf, nr)
                f, r = nf, nr
            rays[d][s] = m
    return rays


def mask_for(s, dirs, rays):
    """Blocker mask for a slider on s: union of its open rays minus board-edge
    squares (Stockfish's `edges` term). Edge occupancy bits are redundant -- an
    edge square is the last of its ray and can only ever be THE first blocker."""
    full = 0
    for d in dirs:
        full |= rays[d][s]
    edges = ((RANK_BB[0] | RANK_BB[7]) & ~RANK_BB[s >> 3]) \
          | ((FILE_BB[0] | FILE_BB[7]) & ~FILE_BB[s & 7])
    return full & ~edges


def attacks_walk(s, dirs, occ):
    """Slider attacks on s given occupancy occ. Each ray extends up to and
    INCLUDING the first blocking square (Stockfish convention); quiet moves are
    atk & ~occ, captures atk & enemy."""
    f, r = s & 7, s >> 3
    m = 0
    for d in dirs:
        nf, nr = f + DF[d], r + DR[d]
        while 0 <= nf < 8 and 0 <= nr < 8:
            b = 1 << sq(nf, nr)
            m |= b
            if occ & b:
                break
            nf += DF[d]
            nr += DR[d]
    return m


def attacks_walk2(s, dirs, occ, rays):
    """Independent re-implementation (bit ops on precomputed ray masks + first
    blocker via ctz/clz) used to cross-check the filled tables. Same
    include-the-blocker convention as attacks_walk."""
    inc = {0: True, 1: False, 2: True, 3: False, 4: True, 5: True, 6: False, 7: False}
    m = 0
    for d in dirs:
        R = rays[d][s]
        h = occ & R
        if not h:
            m |= R                      # no blocker anywhere on this ray -> full ray
            continue
        t = (h & -h).bit_length() - 1   # ctzll
        if not inc[d]:                  # decreasing direction: highest bit
            t = h.bit_length() - 1
        m |= R & ((1 << (t + 1)) - 1) if inc[d] else R & ~((1 << t) - 1)
    return m


def submask_list(mask):
    """All subsets of mask, including 0."""
    out = []
    s = mask
    while True:
        out.append(s)
        if not s:
            break
        s = (s - 1) & mask
    return out


def idx_of(sub, m, sh):
    """Index exactly as C++ computes it: U64 multiply wraps mod 2^64."""
    return ((sub * m) % M64P1) >> sh


class SFPRNG:
    """Exact replica of Stockfish's PRNG (src/misc.h). xorshift* with a 64-bit
    multiplier; sparse_rand() ANDs three outputs so ~1/8 of bits are set."""

    __slots__ = ("s",)

    def __init__(self, seed):
        self.s = (seed & MASK63) or 1     # SF asserts nonzero state

    def rand64(self):
        s = self.s
        s ^= s >> 12;      s &= MASK63
        s ^= (s << 25);    s &= MASK63
        s ^= s >> 27;      s &= MASK63
        self.s = s
        return (s * 0x2545F4914F6CDD1D) % M64P1   # 2685821657736338717

    def sparse_rand(self):
        return self.rand64() & self.rand64() & self.rand64()


# Stockfish's fixed PRNG seeds for 64-bit builds, indexed by rank
# (init_magics in src/attacks.cpp of official-stockfish/Stockfish master).
SF_SEEDS = [728, 10316, 55013, 32803, 12281, 15100, 16645, 255]


def derive_state(s, stage):
    """Deterministic per-(square,stage) PRNG state: SF's rank seed for the tight-
    shift stage, a fixed perturbation for the fallback. Probe/full agree."""
    base = SF_SEEDS[s >> 3]
    return (base ^ 0x5EED5EED) if stage else base


def find_magic(mask, subs, refs, name, s):
    """Search for a magic number. Returns (magic, shift, table, verified, draws).

    Stage 0: tight shift 64-k (region exactly 2^k entries), Stockfish's scheme.
    Stage 1 (safety net): suboptimal shift 63-k (region x2); should never fire.
    Candidates are SFPRNG sparse_rand() gated by popcount((m*mask)>>56)>=6,
    exactly like init_magics; gate failures are free redraws and do not count
    against the budget. The table is filled as a side effect of verification
    (Stockfish's epoch trick), so the winning candidate leaves it ready."""
    k = mask.bit_count()
    for stage in range(2):
        shift = 64 - k - stage
        size = 1 << (64 - shift)
        rng = SFPRNG(derive_state(s, stage))
        epoch = [0] * size
        table = [0] * size
        cnt = 0
        draws = 0
        budget = B_OPT if stage == 0 else B_SUB
        while True:
            m = rng.sparse_rand()
            draws += 1
            if (((m * mask) % M64P1) >> 56).bit_count() < 6:
                continue          # Stockfish's gate; failed draws are free
            cnt += 1
            ok = True
            for i, sub in enumerate(subs):
                idx = ((sub * m) % M64P1) >> shift
                e = epoch[idx]
                if e < cnt:
                    epoch[idx] = cnt
                    table[idx] = refs[i]
                elif table[idx] != refs[i]:
                    ok = False
                    break
            if ok:
                return m, shift, table, cnt, draws
            if cnt >= budget or draws >= DRAW_CAP:
                break
    raise RuntimeError(f"no magic found for {name} s={sq_name(s)} mask {mask:#018x}")


def sq_name(s):
    return "abcdefgh"[s & 7] + str(1 + (s >> 3))


def gen_table(name, dirs, rays):
    """Build (info[64], flat table) for one piece type. Returns stats too."""
    info = []
    table = []
    offset = 0
    ks = []
    fallbacks = []
    worst = (0, "", 0)   # (verified, name, k)
    t0 = time.time()
    for s in range(64):
        mask = mask_for(s, dirs, rays)
        k = mask.bit_count()
        subs = submask_list(mask)
        refs = [attacks_walk(s, dirs, sub) for sub in subs]
        magic, sh, region, verified, _draws = find_magic(mask, subs, refs, name, s)
        if sh != 64 - k:
            fallbacks.append(s)
        if verified > worst[0]:
            worst = (verified, sq_name(s), k)

        # Cross-check every entry against the independent bit-op implementation.
        for sub in subs:
            idx = idx_of(sub, magic, sh)
            assert region[idx] == attacks_walk2(s, dirs, sub, rays), \
                f"{name} s={s}: table mismatch for occ {sub:#x}"

        info.append((mask, magic, sh, offset))
        ks.append(k)
        table.extend(region)
        offset += 1 << (64 - sh)
    dt = time.time() - t0
    fb = f", suboptimal shift on {[sq_name(x) for x in fallbacks]}" if fallbacks else ""
    print(f"  {name:6s}: {len(table):>8} entries ({len(table)*8/1e6:.2f} MiB), "
          f"k={min(ks)}..{max(ks)}, worst square {worst[1]} (k={worst[2]}) needed "
          f"{worst[0]} verified candidates, {dt:.1f}s{fb}")
    return info, table


def emit_header(bishop_info, bishop_table, rook_info, rook_table):
    def fmt_infos(infos):
        rows = []
        for i, (mask, magic, sh, off) in enumerate(infos):
            rows.append(f"    {{0x{mask:016X}ULL, 0x{magic:016X}ULL, {sh}, {off}}},"
                        f" // s={i}")
        return "\n".join(rows)

    def fmt_table(tbl):
        lines = []
        for i in range(0, len(tbl), 8):
            chunk = ", ".join(f"0x{v:016X}ULL" for v in tbl[i:i + 8])
            lines.append(f"    {chunk},")
        return "\n".join(lines)

    hdr = f"""// Magic bitboard tables for MyChessBot. GENERATED by tools/make_magic.py -- do not edit.
// Regenerate with: python tools/make_magic.py
//
// Convention: a1 = bit 0 ... h8 = bit 63, sq = rank*8 + file (see Bitboard.h).
// For a slider on square s with occupancy occ the attacked squares are
//     TABLE[TABLE_INFO[s].offset + (((occ & mask) * magic) >> shift)]
// where each table entry lists attacked squares INCLUDING the first blocking
// square of every ray (Stockfish convention): quiet moves = atk & ~occ,
// captures = atk & enemy. Blocker masks exclude board-edge squares; their
// occupancy bits are redundant because an edge square is always last in its
// ray and can only ever be THE first blocker.

#pragma once
#include "Bitboard.h"

namespace magic {{

struct Info {{ U64 mask; U64 magic; unsigned shift; int offset; }};

constexpr int BISHOP_TABLE_SIZE = {len(bishop_table)};   // entries in bishopAttacks[]
constexpr int ROOK_TABLE_SIZE   = {len(rook_table)};     // entries in rookAttacks[]

// Per-square parameters: blocker mask, magic number, shift, and the offset of
// this square's region inside the flat attack table below.
constexpr Info bishop[64] = {{
{fmt_infos(bishop_info)}
}};

constexpr Info rook[64] = {{
{fmt_infos(rook_info)}
}};

// Flat attack tables, one contiguous region per square (see offsets above).
constexpr U64 bishopAttacks[BISHOP_TABLE_SIZE] = {{
{fmt_table(bishop_table)}
}};

constexpr U64 rookAttacks[ROOK_TABLE_SIZE] = {{
{fmt_table(rook_table)}
}};

inline constexpr int index(const Info& i, U64 occ) {{
    return (int)(((occ & i.mask) * i.magic) >> i.shift);
}}

// Attacks of a bishop / rook on square s given the full occupancy bitboard.
inline constexpr U64 bishopAtk(int s, U64 occ) {{
    return bishopAttacks[bishop[s].offset + index(bishop[s], occ)];
}}

inline constexpr U64 rookAtk(int s, U64 occ) {{
    return rookAttacks[rook[s].offset + index(rook[s], occ)];
}}

}} // namespace magic
"""
    OUT.write_text(hdr, encoding="utf-8", newline="\n")
    print(f"wrote {OUT} ({OUT.stat().st_size/1e6:.2f} MB)")


def main():
    global B_OPT, B_SUB
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--opt-tries", type=int, default=0,
                    help=f"override stage 0 budget (default {B_OPT})")
    ap.add_argument("--sub-tries", type=int, default=0,
                    help=f"override stage 1 budget (default {B_SUB})")
    ap.add_argument("--probe", action="store_true",
                    help="search all 128 masks (no table fill) to check feasibility/timing")
    args = ap.parse_args()

    if args.opt_tries:
        B_OPT = args.opt_tries
    if args.sub_tries:
        B_SUB = args.sub_tries

    rays = build_rays()

    if args.probe:
        t0 = time.time()
        n_fb = 0
        worst = (0, "", 0)
        for name, dirs in (("bishop", BISHOP_DIRS), ("rook", ROOK_DIRS)):
            for s in range(64):
                mask = mask_for(s, dirs, rays)
                subs = submask_list(mask)
                refs = [attacks_walk(s, dirs, sub) for sub in subs]
                _m, sh, _t, verified, draws = find_magic(mask, subs, refs, name, s)
                if sh != 64 - mask.bit_count():
                    n_fb += 1
                    print(f"probe {name} s={sq_name(s):>2s}: k={mask.bit_count():2d} "
                          f"SUBOPTIMAL shift={sh}")
                if verified > worst[0]:
                    worst = (verified, name + "/" + sq_name(s), mask.bit_count())
        dt = time.time() - t0
        print(f"probe: all 128 squares solved in {dt:.1f}s; "
              f"{n_fb}/128 fell back to suboptimal shift; "
              f"worst {worst[1]} (k={worst[2]}) needed {worst[0]} verified candidates")
        return

    bishop_info, bishop_table = gen_table("bishop", BISHOP_DIRS, rays)
    rook_info, rook_table = gen_table("rook", ROOK_DIRS, rays)
    emit_header(bishop_info, bishop_table, rook_info, rook_table)


if __name__ == "__main__":
    main()
