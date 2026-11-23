#include "Board.h"
#include "MagicTables.h"
#include "Moves.h"
#include <cctype>
#include <cstdio>
#include <cstdlib>

int Board::pieceAt(int s) const {
    U64 b = sqToBitBoard(s);
    for (int i = 0; i < 12; ++i) if (bitBoard[i] & b) return i;
    return -1;
}

// ---------------------------------------------------------------------------
// make / unmove — the internal move API. All state changes are gathered before
// mutation so that EP captures, promotions and castling all restore exactly.
// ---------------------------------------------------------------------------

void Board::move(const Move& m) {
    Hist h;
    h.mv = m;
    h.wasWhite = whiteToMove;
    int from = m.from, to = m.to, pc = m.pc;
    bool w = whiteToMove;

    // --- capture info first (before any mutation) ---
    if (m.isEp()) {
        h.capSq = w ? epSquare - 8 : epSquare + 8; // the captured pawn's square
        h.captured = w ? BP : WP;                  // EP always removes an enemy pawn
    } else if (occAll & sqToBitBoard(to)) {
        h.capSq = to;
        h.captured = pieceAt(to);
    }

    h.prevEp = epSquare;
    h.prevCastling = castling;
    h.prevHalfmove = halfmoveClock;
    hist_.push_back(h);

    U64 bf = sqToBitBoard(from), bt = sqToBitBoard(to);

    // --- moving piece: from -> to (or promotion) ---
    bitBoard[pc] &= ~bf;
    sideOcc(w) &= ~bf;
    if (m.isPromo()) {
        int pcode = w ? (int)m.promo : 6 + (int)m.promo; // typeOf index -> mover's color code
        bitBoard[pcode] |= bt;
    } else {
        bitBoard[pc] |= bt;
    }
    sideOcc(w) |= bt;

    // --- castling: the rook jumps too (king move itself handled above) ---
    if (m.isCastle()) {
        int rcode = w ? WR : BR;
        U64 rb  = sqToBitBoard(w ? (m.castle > 0 ? H1 : A1) : (m.castle > 0 ? H8 : A8)); // rook's home square
        U64 rbt = sqToBitBoard(w ? (m.castle > 0 ? F1 : D1) : (m.castle > 0 ? F8 : D8)); // where it lands
        bitBoard[rcode] &= ~rb;
        sideOcc(w) &= ~rb;
        bitBoard[rcode] |= rbt;
        sideOcc(w) |= rbt;
    }

    // --- captured piece removed from its square ---
    if (h.capSq >= 0) {
        U64 cb = sqToBitBoard(h.capSq);
        bitBoard[h.captured] &= ~cb;
        sideOcc(!w) &= ~cb;
    }

    occAll = occW | occB; // recompute: cheap, and immune to drift bugs

    // --- castling rights lost when a rook leaves/is captured on its corner ---
    auto loss = [](int sq) {
        if (sq == A1) return 2;   // Q
        if (sq == H1) return 1;   // K
        if (sq == A8) return 8;   // q
        if (sq == H8) return 4;   // k
        return 0;
    };
    castling &= ~(loss(from) | loss(to));
    if (pc == WK || pc == BK) castling &= w ? ~(1 | 2) : ~(4 | 8);

    // --- EP square: set only on a double push, cleared otherwise ---
    bool pawn = (pc == WP || pc == BP);
    epSquare = -1;
    if (pawn && ((to - from) == 16 || (to - from) == -16)) {
        epSquare = w ? from + 8 : from - 8; // midpoint square
    }

    halfmoveClock = (pawn || h.capSq >= 0) ? 0 : halfmoveClock + 1;
    if (pc == WK) kingW = to;
    else if (pc == BK) kingB = to;
    whiteToMove = !w;
}

void Board::unmove() {
    Hist h = hist_.back();
    hist_.pop_back();
    const Move& m = h.mv;
    int from = m.from, to = m.to, pc = m.pc;
    bool w = h.wasWhite;

    U64 bf = sqToBitBoard(from), bt = sqToBitBoard(to);

    // --- moving piece back to 'from' (pawn restored if it was a promotion) ---
    if (m.isPromo()) {
        int pcode = w ? (int)m.promo : 6 + (int)m.promo;
        bitBoard[pcode] &= ~bt;   // remove the promoted piece
    } else {
        bitBoard[pc] &= ~bt;
    }
    sideOcc(w) &= ~bt;        // destination no longer occupied by our mover
    bitBoard[pc] |= bf;           // pc is WP/BP for promotions, so this restores the pawn too
    sideOcc(w) |= bf;

    // --- castling: rook back to its home square ---
    if (m.isCastle()) {
        int rcode = w ? WR : BR;
        U64 rb  = sqToBitBoard(w ? (m.castle > 0 ? H1 : A1) : (m.castle > 0 ? H8 : A8));
        U64 rbt = sqToBitBoard(w ? (m.castle > 0 ? F1 : D1) : (m.castle > 0 ? F8 : D8));
        bitBoard[rcode] &= ~rbt;
        sideOcc(w) &= ~rbt;
        bitBoard[rcode] |= rb;
        sideOcc(w) |= rb;
    }

    // --- captured piece restored ---
    if (h.capSq >= 0) {
        U64 cb = sqToBitBoard(h.capSq);
        bitBoard[h.captured] |= cb;
        sideOcc(!w) |= cb;
    }

    occAll = occW | occB;
    epSquare = h.prevEp;
    castling = h.prevCastling;
    halfmoveClock = h.prevHalfmove;
    if (pc == WK) kingW = from;
    else if (pc == BK) kingB = from;
    whiteToMove = w;
}

// ---------------------------------------------------------------------------
// FEN parse / print
// ---------------------------------------------------------------------------

namespace {
int pieceCode(char c) {
    switch (c) {
        case 'P': return WP;  case 'N': return WN;  case 'B': return WB;
        case 'R': return WR;  case 'Q': return WQ;  case 'K': return WK;
        case 'p': return BP;  case 'n': return BN;  case 'b': return BB;
        case 'r': return BR;  case 'q': return BQ;  case 'k': return BK;
    }
    return -1;
}
const char* pieceLetter(int code) { // WP..WK -> P N B R Q K ; BP..BK -> p n b r q k
    static const char LUT[12] = {'P','N','B','R','Q','K','p','n','b','r','q','k'};
    return &LUT[code];
}
} // namespace

bool Board::setFen(const std::string& fen) {
    for (int i = 0; i < 12; ++i) bitBoard[i] = 0;
    occW = occB = occAll = 0;
    whiteToMove = true; castling = 0; epSquare = -1; halfmoveClock = 0;
    kingW = E1; kingB = E8; hist_.clear();

    // tokenize on whitespace (up to 6 fields)
    std::string fields[6]; int nf = 0;
    size_t i = 0, n = fen.size();
    while (i < n && nf < 6) {
        while (i < n && isspace((unsigned char)fen[i])) ++i;
        if (i >= n) break;
        size_t j = i;
        while (j < n && !isspace((unsigned char)fen[j])) ++j;
        fields[nf++] = fen.substr(i, j - i);
        i = j;
    }
    if (nf < 4) return false;

    // --- placement: first group is rank 8 ---
    const std::string& pl = fields[0];
    size_t pos = 0;
    for (int g = 0; g < 8 && pos <= pl.size(); ++g) {
        int r = 7 - g; // bitboard rank of this FEN group
        int f = 0;
        while (pos < pl.size() && pl[pos] != '/') {
            char c = pl[pos++];
            if (c >= '1' && c <= '8') { f += c - '0'; continue; }
            int code = pieceCode(c);
            if (code < 0 || f > 7) return false;
            U64 b = sqToBitBoard(SQ(f, r));
            bitBoard[code] |= b;
            if (isWhite(code)) occW |= b; else occB |= b;
            if (c == 'K') kingW = SQ(f, r);
            if (c == 'k') kingB = SQ(f, r);
            ++f;
        }
        if (g < 7) { if (pos >= pl.size() || pl[pos] != '/') return false; ++pos; }
    }

    // --- side to move ---
    whiteToMove = fields[1] == "w";

    // --- castling rights (UCI order KQkq -> bits 1,2,4,8) ---
    for (char c : fields[2]) {
        if      (c == 'K') castling |= 1;
        else if (c == 'Q') castling |= 2;
        else if (c == 'k') castling |= 4;
        else if (c == 'q') castling |= 8;
    }

    // --- en passant target square, parsed directly from the FEN field ---
    const std::string& ep = fields[3];
    if (ep != "-") {
        if (ep.size() != 2 || ep[0] < 'a' || ep[0] > 'h' || ep[1] < '1' || ep[1] > '8') return false;
        epSquare = SQ(ep[0] - 'a', ep[1] - '1'); // white's EP capture lands on rank 5, black's on rank 4 — rules handle it in movegen
    }

    if (nf >= 5) halfmoveClock = (unsigned)std::atoi(fields[4].c_str());
    occAll = occW | occB;
    return true;
}

std::string Board::toFen() const {
    char buf[256]; size_t o = 0;
    for (int r = 7; r >= 0; --r) {
        int run = 0;
        for (int f = 0; f < 8; ++f) {
            U64 b = sqToBitBoard(SQ(f, r));
            int code = -1;
            for (int i = 0; i < 12; ++i) if (bitBoard[i] & b) { code = i; break; }
            if (code < 0) { ++run; continue; }
            if (run) { buf[o++] = '0' + run; run = 0; } // runs are at most 8: single digit
            buf[o++] = pieceLetter(code)[0];
        }
        if (run) buf[o++] = '0' + run;
        if (r > 0) buf[o++] = '/';
    }

    char tail[96] = "";
    int c = castling;
    std::string cs;
    if (c & 1) cs += "K";
    if (c & 2) cs += "Q";
    if (c & 4) cs += "k";
    if (c & 8) cs += "q";
    if (cs.empty()) cs = "-";

    std::string epf = (epSquare >= 0)
        ? std::string(1, char('a' + (epSquare & 7))) + char('1' + ((epSquare >> 3) + 1))
        : "-";

    std::snprintf(tail, sizeof tail, " %c %s %s %u 1",
                  whiteToMove ? 'w' : 'b', cs.c_str(), epf.c_str(), halfmoveClock);
    return std::string(buf).append(tail);
}
