#pragma once
#include <string>
#include <vector>
#include "Attacks.h"  // attack tables (AT()) used by sqAttacked()
#include "Bitboard.h"
#include "MagicTables.h"  // precomputed magic bitboard slider attacks
#include "Moves.h"  // full Move definition needed for the Hist member below

class Board {
   public:
    // Piece bitboards indexed by WP..BK (exposed for a future eval function).
    U64 bitBoard[12] = {};
    U64 occW = 0, occB = 0, occAll = 0;
    bool whiteToMove = true;
    int castling = 0;   // bitmask: K=1 Q=2 k=4 q=8 (UCI order)
    int epSquare = -1;  // EP target square index or -1
    unsigned halfmoveClock = 0;
    int kingW = E1, kingB = E8;

    bool setFen(const std::string& fen);  // false on malformed input
    std::string toFen() const;  // normalized FEN (fullmove clock reset)

    int pieceAt(int s) const;  // WP..BK or -1

    void moveOnlyBitBoard(const Move& m); // move only the bitboard state
    void move(const Move& m);  // move — internal API, no UCI strings involved
    void unmove();             // exact inverse of the last move()

    // Is square s attacked by pieces of side `byWhite`? Templated so the compiler
    // can (probably) drop one branch. Used for castling checks and in-check tests.
    template <bool ByWhite>
    bool sqAttacked(int s) const {

        // Magic bitboards: slider attack is symmetric, so a rook/queen "t" attacks "s"
        // if "s" lies in the rook-attack set of square t — equivalently, "t" lies in
        // the rook-attack set computed from s.

        if (ByWhite) {
            if ((bitBoard[WP] & AT().wPawnAtk[s]) | (bitBoard[WN] & AT().knight[s]) |
                (bitBoard[WK] & AT().king[s]) |
                ((bitBoard[WR] | bitBoard[WQ]) & magic::rookAtk(s, occAll)) |
                (bitBoard[WB] | bitBoard[WQ]) & magic::bishopAtk(s, occAll)) {
                return true;
            } else {
                return false;
            }

        }

        else {
            if ((bitBoard[BP] & AT().bPawnAtk[s]) | (bitBoard[BN] & AT().knight[s]) |
                (bitBoard[BK] & AT().king[s]) |
                ((bitBoard[BR] | bitBoard[BQ]) & magic::rookAtk(s, occAll)) |
                (bitBoard[BB] | bitBoard[BQ]) & magic::bishopAtk(s, occAll)) {
                return true;
            } else {
                return false;
            }
        }
    }

    // Input is True if the king of side `whiteSide` is currently attacked by opponent.
    inline bool sideInCheck(bool whiteSide) const {
        return whiteSide ? sqAttacked<false>(kingW) : sqAttacked<true>(kingB);
    }

   private:
    struct Hist {
        Move mv;
        int captured = -1;  // piece code of the captured piece, or -1
        int capSq =
            -1;  // square where capture happened (EP pawn's square for EP)
        bool wasWhite = true;  // side that made the move
        int prevEp = -1;
        unsigned prevCastling = 0;
        unsigned prevHalfmove = 0;
    };
    std::vector<Hist> hist_;

    U64& sideOcc(bool w) { return w ? occW : occB; }
};
