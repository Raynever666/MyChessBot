#pragma once
#include "Bitboard.h"
#include <string>

// Internal move representation. UCI strings are only produced at the CLI edge;
// the engine core operates exclusively on Move objects via Board::move/unmake.
struct Move {
    unsigned from   : 6; // square index a1=0 .. h8=63
    unsigned to     : 6;
    unsigned pc     : 4; // piece code of the moved piece (WP/BP for promotions)
    unsigned promo  : 3; // promotion target typeOf: N=1,B=2,R=3,Q=4, else 0
    unsigned ep     : 1; // en passant capture flag
    int      castle : 2; // +1 kingside, -1 queenside, 0 none

    constexpr Move() : from(0), to(0), pc(0), promo(0), ep(0), castle(0) {}
    constexpr Move(int f, int t, int piece)
        : from(f & 63), to(t & 63), pc(piece & 15), promo(0), ep(0), castle(0) {}

    bool isPromo() const { return promo != 0; }
    bool isEp()    const { return ep != 0; }
    bool isCastle()const { return castle != 0; }
};

// UCI string, built only at the CLI edge.
inline std::string toUci(const Move& m) {
    char buf[5];
    buf[0] = 'a' + (m.from & 7);
    buf[1] = '1' + (m.from >> 3);
    buf[2] = 'a' + (m.to   & 7);
    buf[3] = '1' + (m.to   >> 3);
    if (m.promo) { buf[4] = " nbrq"[m.promo]; return std::string(buf, 5); }
    return std::string(buf, 4);
}
