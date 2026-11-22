// Debug helper: play one root move, dump resulting FEN + generated legal moves.
#include "Board.h"
#include "Moves.h"
#include "Movegen.h"
#include <cstdio>

static void dump(const char* label, int from, int to) {
    Board b;
    if (!b.setFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1")) return;
    Move m(from, to, WP);
    b.move(m);
    std::printf("%s -> FEN: %s\n", label, b.toFen().c_str());
    Move out[218];
    int n = genLegal(b, out);
    for (int i = 0; i < n; ++i) {
        if (i) std::printf(", ");
        std::printf("%s", toUci(out[i]).c_str());
    }
    std::printf("   [%d moves]\n", n);
}

int main() {
    dump("a2a3", 8, 16);   // a2 -> a3
    dump("b2b3", 9, 17);   // b2 -> b3
    return 0;
}
