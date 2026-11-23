#pragma once
#include <cstdint>

// MyChessBot bitboard convention: a1 = bit 0 ... h8 = bit 63.
// Square index sq = rank*8 + file, ranks bottom-up (rank 1 -> bits 0..7),
// files left-to-right within each rank byte. This is the per-byte-reverse of
// Gigantua's layout; all shift constants in this project are derived for it:
//   white pawn forward <<8, attacks toward a-file <<7 / toward h-file <<9
//   black  pawn forward >>8, attacks toward a-file >>9 / toward h-file >>7

using U64 = std::uint64_t;

// output square index with file and rank
inline constexpr int SQ(int f, int r) {
    return r * 8 + f;
}  

// output U64 bitboard mask with a square index
constexpr U64 sqToBitBoard(int s) {
    return 1ULL << s;
}

// Named squares used by castling logic.
constexpr int A1 = SQ(0, 0), B1 = SQ(1, 0), C1 = SQ(2, 0), D1 = SQ(3, 0);
constexpr int E1 = SQ(4, 0), F1 = SQ(5, 0), G1 = SQ(6, 0), H1 = SQ(7, 0);
constexpr int A8 = SQ(0, 7), B8 = SQ(1, 7), C8 = SQ(2, 7), D8 = SQ(3, 7);
constexpr int E8 = SQ(4, 7), F8 = SQ(5, 7), G8 = SQ(6, 7), H8 = SQ(7, 7);

// File masks: one bit per rank. FILE_A has offset 0 in every byte; FILE_H offset 7.
constexpr U64 FILE_A = 0x0101010101010101ULL;
inline constexpr U64 fileMask(int f) {
    return FILE_A << f;
}  // a=0x01.., h=0x80.. (shift by f, not 8*f!)
constexpr U64 FILE_H = FILE_A << 7;

// Rank masks: rank r occupies bits [8r, 8r+7].
inline constexpr U64 rankMask(int r) {
    return 0xFFULL << (8 * r);
}

// Piece codes: white first, then black. typeOf(p) % 6 -> P,N,B,R,Q,K = 0->5.
enum Piece : int {
    WP = 0,   // White Pawn
    WN = 1,   // White Knight
    WB = 2,   // White Bishop
    WR = 3,   // White Rook
    WQ = 4,   // White Queen
    WK = 5,   // White King
    BP = 6,   // Black Pawn
    BN = 7,   // Black Knight
    BB = 8,   // Black Bishop
    BR = 9,   // Black Rook
    BQ = 10,  // Black Queen
    BK = 11   // Black King
};

inline constexpr bool isWhite(int p) {
    return p < 6;
}
inline constexpr int typeOf(int p) {
    return p % 6;
}  // P,N,B,R,Q,K -> 0->5 (K unused in practice)
