#pragma once
#include <cstdint>
#include "Board.h"


// Pseudo-legal generation + legality filtering via make/unmove and an own-king
// attacked check. We deliberately do NOT port Gigantua's pin/checkmask/X-ray
// scheme — see README.md for the rationale (far lower bug surface, fits the
// required move()/unmove() API).

int genLegal(Board& b, Move* out);  // fills up to 218 moves; returns count

inline int genLegal_Prefetch(Board& b, Move* out) {
    __builtin_prefetch(magic::bishop, 0, 3);
    __builtin_prefetch(magic::rook, 0, 3);
    __builtin_prefetch(magic::bishopAttacks, 0, 2);
    __builtin_prefetch(magic::rookAttacks, 0, 2);
    return genLegal(b, out);
};  // genLegal but with prefetch hint for better? cache hit

std::uint64_t perft(Board& b, int depth);
