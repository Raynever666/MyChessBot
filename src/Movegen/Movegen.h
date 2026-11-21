#pragma once
#include "Board.h"
#include <cstdint>

// Pseudo-legal generation + legality filtering via make/unmake and an own-king
// attacked check. We deliberately do NOT port Gigantua's pin/checkmask/X-ray
// scheme — see README.md for the rationale (far lower bug surface, fits the
// required move()/unmake() API).

int genLegal(Board& b, Move* out); // fills up to 256 moves; returns count

std::uint64_t perft(Board& b, int depth);
