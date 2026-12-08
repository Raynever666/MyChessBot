#pragma once
#include <cstdint>
#include "Board.h"


// Pseudo-legal generation + legality filtering via a pin-mask / attack-table
// test (no make/unmove). Castling is pre-validated at generation time. See
// genLegal in Movegen.cpp for the scheme and its special cases (EP, pins, check).

int genLegal(Board& b, Move* out);  // fills up to 218 moves; returns count

std::uint64_t perft(Board& b, int depth);
