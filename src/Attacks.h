#pragma once
#include "Bitboard.h"

// Compile-time attack tables. No big lookup files; knight/king masks from explicit delta walks; slider attacks
// come from the precomputed magic bitboard tables in MagicTables.h.

struct AttackTables {
    U64 knight[64];  // squares attacked by a knight on s
    U64 king[64];    // squares attacked by a king on s (== 8-neighbourhood)
    U64 wPawnAtk
        [64];  // for target square s: sources of white pawns attacking it
    U64 bPawnAtk[64];  // same for black pawns
};

namespace detail {

inline constexpr bool inB(int f, int r) {
    return (unsigned)f < 8u && (unsigned)r < 8u;
}

// Direction order: N S E W NE NW SE SW. Square-index deltas: +8 -8 +1 -1 +9 +7 -7 -9.
// (Used by the king-table construction below; slider rays live in MagicTables.h.)
inline constexpr int DF[8] = {0, 0, +1, -1, +1, -1, +1, -1};
inline constexpr int DR[8] = {+1, -1, 0, 0, +1, +1, -1, -1};

constexpr AttackTables buildAttackTables() {
    AttackTables t{};
    const int KNF[8] = {-1, +1, -2, +2, -2, +2, -1, +1};
    const int KNR[8] = {-2, -2, -1, -1, +1, +1, +2, +2};
    for (int s = 0; s < 64; ++s) {
        int f = s & 7, r = s >> 3;
        U64 kn = 0, kg = 0;
        for (int i = 0; i < 8; ++i) {
            if (inB(f + KNF[i], r + KNR[i])) {
                kn |= sqToBitBoard(SQ(f + KNF[i], r + KNR[i]));
            }
        }
        for (int d = 0; d < 8; ++d) {
            if (inB(f + DF[d], r + DR[d])) {
                kg |= sqToBitBoard(SQ(f + DF[d], r + DR[d]));
            }
        }
        t.knight[s] = kn;
        t.king[s] = kg;
    }
    for (int s = 0; s < 64; ++s) {
        int f = s & 7, r = s >> 3;
        U64 w = 0, b = 0;
        if (r >= 1) {  // white pawns one rank below attack upward into s
            if (f >= 1)
                w |= sqToBitBoard(SQ(f - 1, r - 1));
            if (f <= 6)
                w |= sqToBitBoard(SQ(f + 1, r - 1));
        }
        if (r <= 6) {  // black pawns one rank above attack downward into s
            if (f >= 1)
                b |= sqToBitBoard(SQ(f - 1, r + 1));
            if (f <= 6)
                b |= sqToBitBoard(SQ(f + 1, r + 1));
        }
        t.wPawnAtk[s] = w;
        t.bPawnAtk[s] = b;
    }
    return t;
}

inline const AttackTables& AT() {
    static constexpr AttackTables v = buildAttackTables();
    return v;
}

}  // namespace detail

using detail::
    AT;  // global accessor for the attack tables (Board.h, Movegen.cpp)
