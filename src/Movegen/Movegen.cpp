#include "Movegen.h"
#include <corecrt_memory.h>
#include <cstdint>
#include <cstring>
#include "Bitboard.h"
#include "Moves.h"

namespace {

// ---------------------------------------------------------------------------
// Pseudo-legal generation, per source square. Templated on the moving side so
// piece codes and shift directions are compile-time constants (Gigantua-style).
// ---------------------------------------------------------------------------

template <bool W>
void genPawns(const Board& b, Move* out, int& n) {
    const U64 p = b.bitBoard[W ? WP : BP];
    if (!p)
        return;
    const U64 occ = b.occAll;
    const U64 enemy = W ? b.occB : b.occW;

    auto addPush = [&](int s, int t) {
        // Source-rank check in bitboard ranks: white pawns promote pushing from
        // rank 7 (r==6); black pawns promoting push from rank 2 (r==1).
        if ((W && (s >> 3) == 6) || (!W && (s >> 3) == 1)) {
            for (unsigned pr = 1; pr <= 4; ++pr) {  // N,B,R,Q typeOf indices
                Move m(s, t, W ? WP : BP);
                m.promo = pr;
                out[n++] = m;
            }
        }

        else {
            out[n++] = Move(s, t, W ? WP : BP);
        }
    };

    U64 pp = p;
    while (pp) {
        // counts the number of trailing 0-bits
        int s = __builtin_ctzll(pp);

        pp &= pp - 1;
        int file = s & 7, rank = s >> 3;

        // Rank guards keep every shift in-bounds even for illegal FENs that
        // place pawns on rank 1/8 (perft never reaches such positions).
        if (W) {
            // single push
            if (rank < 7 && !(occ & sqToBitBoard(s + 8)))
                addPush(s, s + 8);
            // double push from rank 2 only
            if (rank == 1 &&
                !(occ & (sqToBitBoard(s + 8) | sqToBitBoard(s + 16))))
                addPush(s, s + 16);
            // captures: toward h-file is s+9 (f<7), toward a-file is s+7 (f>0)
            if (rank < 7 && file < 7 && (enemy & sqToBitBoard(s + 9)))
                addPush(s, s + 9);
            if (rank < 7 && file > 0 && (enemy & sqToBitBoard(s + 7)))
                addPush(s, s + 7);
        } else {
            // single push
            if (rank > 0 && !(occ & sqToBitBoard(s - 8)))
                addPush(s, s - 8);
            // double push from rank 7 only
            if (rank == 6 &&
                !(occ & (sqToBitBoard(s - 8) | sqToBitBoard(s - 16))))
                addPush(s, s - 16);
            // captures: toward h-file is s-7 (f<7), toward a-file is s-9 (f>0)
            if (rank > 0 && file < 7 && (enemy & sqToBitBoard(s - 7)))
                addPush(s, s - 7);
            if (rank > 0 && file > 0 && (enemy & sqToBitBoard(s - 9)))
                addPush(s, s - 9);
        }
    }

    // en passant: any of our pawns attacking the EP square?
    int ep = b.epSquare;
    if (ep >= 0) {
        U64 srcs = ((W ? AT().wPawnAtk[ep] : AT().bPawnAtk[ep]) & p);
        while (srcs) {
            int s = __builtin_ctzll(srcs);
            srcs &= srcs - 1;
            Move m(s, ep, W ? WP : BP);
            m.ep = 1;
            out[n++] = m;
        }
    }
}

template <bool W>
void genStep(const Board& b, int code, const U64 mask[64], Move* out, int& n) {
    U64 m = b.bitBoard[code];
    if (!m)
        return;
    const U64 occ = b.occAll;
    const U64 enemy = W ? b.occB : b.occW;
    while (m) {
        int s = __builtin_ctzll(m);
        m &= m - 1;
        U64 tg = mask[s];
        U64 quiet = tg & ~occ;
        while (quiet) {
            int t = __builtin_ctzll(quiet);
            quiet &= quiet - 1;
            out[n++] = Move(s, t, code);
        }
        U64 caps = tg & enemy;
        while (caps) {
            int t = __builtin_ctzll(caps);
            caps &= caps - 1;
            out[n++] = Move(s, t, code);
        }
    }
}

// Line families for slider generation (magic bitboard lookups). Queen = both.
enum { SLIDER_ROOK = 1u, SLIDER_BISHOP = 2u };

template <bool W>
void genSlider(const Board& b, int code, unsigned lines, Move* out, int& n) {
    U64 m = b.bitBoard[code];
    if (!m)
        return;
    const U64 occ = b.occAll;
    const U64 enemy = W ? b.occB : b.occW;
    while (m) {
        int s = __builtin_ctzll(m);
        m &= m - 1;
        // Magic bitboards: attacked squares including the first blocker per ray
        // (Stockfish convention). Quiet moves stop before blockers, captures hit them.
        U64 atk = (lines & SLIDER_ROOK) ? magic::rookAtk(s, occ) : 0;
        if (lines & SLIDER_BISHOP)
            atk |= magic::bishopAtk(s, occ);
        U64 quiet = atk & ~occ;
        while (quiet) {
            int t = __builtin_ctzll(quiet);
            quiet &= quiet - 1;
            out[n++] = Move(s, t, code);
        }
        U64 caps = atk & enemy;
        while (caps) {
            int t = __builtin_ctzll(caps);
            caps &= caps - 1;
            out[n++] = Move(s, t, code);
        }
    }
}

template <bool W>
void genCastling(const Board& b, Move* out, int& n) {
    if (W) {
        const U64 wr = b.bitBoard[WR];
        auto notAttacked = [&](int sq) {
            return !b.sqAttacked<false>(sq);
        };  // attacked by black?
        if ((b.castling & 1) && b.kingW == E1 && (wr & sqToBitBoard(H1)) != 0 &&
            !(b.occAll & (sqToBitBoard(F1) | sqToBitBoard(G1))) &&
            notAttacked(E1) && notAttacked(F1) && notAttacked(G1)) {
            Move m(E1, G1, WK);
            m.castle = +1;
            out[n++] = m;
        }
        if ((b.castling & 2) && b.kingW == E1 && (wr & sqToBitBoard(A1)) != 0 &&
            !(b.occAll &
              (sqToBitBoard(B1) | sqToBitBoard(C1) | sqToBitBoard(D1))) &&
            notAttacked(E1) && notAttacked(D1) && notAttacked(C1)) {
            Move m(E1, C1, WK);
            m.castle = -1;
            out[n++] = m;
        }
    } else {
        const U64 br = b.bitBoard[BR];
        auto notAttacked = [&](int sq) {
            return !b.sqAttacked<true>(sq);
        };  // attacked by white?
        if ((b.castling & 4) && b.kingB == E8 && (br & sqToBitBoard(H8)) != 0 &&
            !(b.occAll & (sqToBitBoard(F8) | sqToBitBoard(G8))) &&
            notAttacked(E8) && notAttacked(F8) && notAttacked(G8)) {
            Move m(E8, G8, BK);
            m.castle = +1;
            out[n++] = m;
        }
        if ((b.castling & 8) && b.kingB == E8 && (br & sqToBitBoard(A8)) != 0 &&
            !(b.occAll &
              (sqToBitBoard(B8) | sqToBitBoard(C8) | sqToBitBoard(D8))) &&
            notAttacked(E8) && notAttacked(D8) && notAttacked(C8)) {
            Move m(E8, C8, BK);
            m.castle = -1;
            out[n++] = m;
        }
    }
}

template <bool W>
int genPseudo(const Board& b, Move* out) {
    int n = 0;
    if (W) {
        genPawns<true>(b, out, n);
        genStep<true>(b, WN, AT().knight, out, n);
        genSlider<true>(b, WB, SLIDER_BISHOP, out, n);
        genSlider<true>(b, WR, SLIDER_ROOK, out, n);
        genSlider<true>(b, WQ, SLIDER_ROOK | SLIDER_BISHOP, out, n);
        genStep<true>(b, WK, AT().king, out, n);
        genCastling<true>(b, out, n);
    }

    else {
        genPawns<false>(b, out, n);
        genStep<false>(b, BN, AT().knight, out, n);
        genSlider<false>(b, BB, SLIDER_BISHOP, out, n);
        genSlider<false>(b, BR, SLIDER_ROOK, out, n);
        genSlider<false>(b, BQ, SLIDER_ROOK | SLIDER_BISHOP, out, n);
        genStep<false>(b, BK, AT().king, out, n);
        genCastling<false>(b, out, n);
    }
    return n;
}

// Slider attack test under hypothetical occupancy. W = side whose king is at
// risk; enemies are !W. removedSq (>= 0) excludes a captured slider from the
// scan — sqToBitBoard() has no masking, so -1 must never reach it.
template <bool W>
bool sliderAttacksSq(const Board& b, int sq, U64 occ, int removedSq = -1) {
    const U64 kb = sqToBitBoard(sq);
    const U64 excl = (removedSq >= 0) ? sqToBitBoard(removedSq)
                                      : 0;  // captured slider excluded
    if (W) {  // black sliders threaten a white square
        U64 r = b.bitBoard[BR] & ~excl;
        while (r) {
            int x = __builtin_ctzll(r);
            r &= r - 1;
            if (magic::rookAtk(x, occ) & kb)
                return true;
        }
        U64 bs = b.bitBoard[BB] & ~excl;
        while (bs) {
            int x = __builtin_ctzll(bs);
            bs &= bs - 1;
            if (magic::bishopAtk(x, occ) & kb)
                return true;
        }
        U64 q = b.bitBoard[BQ] & ~excl;
        while (q) {
            int x = __builtin_ctzll(q);
            q &= q - 1;
            if ((magic::rookAtk(x, occ) | magic::bishopAtk(x, occ)) & kb)
                return true;
        }
    } else {  // white sliders threaten a black square
        U64 r = b.bitBoard[WR] & ~excl;
        while (r) {
            int x = __builtin_ctzll(r);
            r &= r - 1;
            if (magic::rookAtk(x, occ) & kb)
                return true;
        }
        U64 bs = b.bitBoard[WB] & ~excl;
        while (bs) {
            int x = __builtin_ctzll(bs);
            bs &= bs - 1;
            if (magic::bishopAtk(x, occ) & kb)
                return true;
        }
        U64 q = b.bitBoard[WQ] & ~excl;
        while (q) {
            int x = __builtin_ctzll(q);
            q &= q - 1;
            if ((magic::rookAtk(x, occ) | magic::bishopAtk(x, occ)) & kb)
                return true;
        }
    }
    return false;
}

// Is dst attacked by the enemy (!W) once our king has left fromSq? Used for
// king moves: N/K/P attacks come from precomputed tables (occupancy-
// independent), sliders are re-tested with 'from' vacated.
template <bool W>
bool kingDestAttacked(const Board& b, int fromSq, int dst) {
    const U64 occ =
        b.occAll & ~sqToBitBoard(fromSq);  // the king has left 'from'
    if (W)  // white king: is dst attacked by black?
        return ((b.bitBoard[BN] & AT().knight[dst]) |
                (b.bitBoard[BK] & AT().king[dst]) |
                (b.bitBoard[BP] & AT().bPawnAtk[dst])) != 0 ||
               sliderAttacksSq<true>(b, dst, occ);
    return ((b.bitBoard[WN] & AT().knight[dst]) |
            (b.bitBoard[WK] & AT().king[dst]) |
            (b.bitBoard[WP] & AT().wPawnAtk[dst])) != 0 ||
           sliderAttacksSq<false>(b, dst, occ);
}

}  // namespace

// ---------------------------------------------------------------------------
// Legality filter — pin-mask + attack-table test, no make/unmake.
//
// A pseudo-move is illegal iff after it some enemy piece attacks our king.
// For non-king moves only sliders are occupancy-sensitive attackers:
//   * castling : squares pre-validated in genCastling; additionally rejected
//                while we're in check (FIDE forbids castling out of check)
//   * king move: destination must be unattacked once the king leaves 'from'
//   * other    : legal on a fast path unless we're in check, or the piece is
//                pinned (sole blocker between an enemy slider and our king),
//                or it's an EP capture (which also removes capSq). Those cases
//                get a full recheck under hypothetical post-move occupancy: no
//                enemy slider may attack ksq, and any current non-slider checker
//                (N/K/P — attacks are occupancy-independent) must be captured.
// ---------------------------------------------------------------------------

int genLegal(Board& b, Move* out) {
    Move pseudo[512];
    bool W = b.whiteToMove;
    int n = W ? genPseudo<true>(b, pseudo) : genPseudo<false>(b, pseudo);

    const U64 occAll = b.occAll;
    const int ksq = W ? b.kingW : b.kingB;
    const U64 ksqBit = sqToBitBoard(ksq);

    // In check right now? (any enemy piece attacks our king)
    const bool inCheck = W ? b.sqAttacked<false>(ksq) : b.sqAttacked<true>(ksq);

    // Non-slider enemy pieces attacking ksq. Their attacks are occupancy-
    // independent, so a non-king move can only deal with them by capturing;
    // the mask is empty whenever !inCheck.
    const U64 nsCheckers = W ? ((b.bitBoard[BN] & AT().knight[ksq]) |
                                (b.bitBoard[BK] & AT().king[ksq]) |
                                (b.bitBoard[BP] & AT().bPawnAtk[ksq]))
                             : ((b.bitBoard[WN] & AT().knight[ksq]) |
                                (b.bitBoard[WK] & AT().king[ksq]) |
                                (b.bitBoard[WP] & AT().wPawnAtk[ksq]));

    // pinMask: own pieces that are the sole blocker between an enemy slider and
    // our king. Only computed when !inCheck — in check, a piece behind the king
    // on the checking line is not pinned, so those moves fall through to the
    // per-move recheck below instead of trusting pinMask.
    U64 pinMask = 0;
    if (!inCheck) {
        const U64 own = W ? b.occW : b.occB;
        const U64 enemySliders =
            W ? (b.bitBoard[BR] | b.bitBoard[BB] | b.bitBoard[BQ])
              : (b.bitBoard[WR] | b.bitBoard[WB] | b.bitBoard[WQ]);
        U64 ss = enemySliders;
        while (ss) {
            int s = __builtin_ctzll(ss);
            ss &= ss - 1;
            const U64 atk =
                magic::rookAtk(s, occAll) | magic::bishopAtk(s, occAll);
            if (atk & ksqBit)
                continue;  // direct check — impossible here (!inCheck), kept for safety
            U64 cand = own & atk;  // our first blockers on s's rays
            while (cand) {
                int x = __builtin_ctzll(cand);
                cand &= cand - 1;
                const U64 occX = occAll & ~sqToBitBoard(x);
                if ((magic::rookAtk(s, occX) | magic::bishopAtk(s, occX)) &
                    ksqBit)
                    pinMask |= sqToBitBoard(
                        x);  // removing x exposes the king -> pinned
            }
        }
    }

    int k = 0;
    for (int i = 0; i < n; ++i) {
        const Move& m = pseudo[i];

        if (m.isCastle()) {  // squares pre-validated in genCastling
            if (!inCheck)
                out[k++] = m;  // FIDE: no castling out of check
            continue;
        }

        bool legal;
        if (typeOf(m.pc) == 5 /*king*/) {
            legal = W ? !kingDestAttacked<true>(b, m.from, m.to)
                      : !kingDestAttacked<false>(b, m.from, m.to);
        } else if (!inCheck && !(pinMask & sqToBitBoard(m.from)) && !m.isEp()) {
            legal =
                true;  // moving an unpinned piece can't expose the king (EP excluded: it also removes capSq)
        } else {
            // Full recheck under hypothetical occupancy after this move.
            U64 occM = (occAll & ~sqToBitBoard(m.from)) | sqToBitBoard(m.to);
            const int capSq = m.isEp() ? (W ? m.to - 8 : m.to + 8)
                                       : m.to;  // square of the removed piece
            if (m.isEp())
                occM &= ~sqToBitBoard(capSq);  // remove captured pawn
            legal = ((nsCheckers & ~sqToBitBoard(capSq)) ==
                     0) &&  // all current non-slider checkers must be captured
                    (W ? !sliderAttacksSq<true>(
                             b, ksq, occM,
                             m.to)  // no remaining or new slider check
                       : !sliderAttacksSq<false>(b, ksq, occM, m.to));
        }

        if (legal)
            out[k++] = m;
    }
    return k;
}

std::uint64_t perft(Board& b, int depth) {
    if (depth == 0)
        return 1;  // count every leaf position
    Move mv[256];
    int n = genLegal(b, mv);
    std::uint64_t total = 0;
    for (int i = 0; i < n; ++i) {
        b.move(mv[i]);
        total += perft(b, depth - 1);
        b.unmove();
    }
    return total;
}
