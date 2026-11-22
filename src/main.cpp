#include "Board.h"
#include "Movegen.h"
#include "Movegen/Movegen.h"
#include "Moves.h"
#include "Uci/Uci.h"  // legacy interactive UCI stub loop (original skeleton)


#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <string>

// CLI edge: the only place UCI move strings are produced. Internal API is
// Move objects via Board::move()/unmove().
// No arguments -> legacy interactive Uci stub loop (original skeleton behavior).

static void usage() {
    std::fprintf(stderr, "usage: MyChessBot perft <depth> \"<fen>\"\n");
    std::fprintf(stderr,
                 "       MyChessBot fen \"<fen>\"   (print normalized FEN)\n");
    std::fprintf(
        stderr,
        "       MyChessBot               (interactive UCI stub loop)\n");
}

int main(int argc, char** argv) {
    if (argc == 4 && std::string(argv[1]) == "perft") {
        int depth = std::atoi(argv[2]);
        Board b;
        if (!b.setFen(std::string(argv[3]))) {
            std::fprintf(stderr, "bad FEN\n");
            return 1;
        }
        Move mv[218];
        int n = genLegal_Prefetch(b, mv);
        uint64_t total = 0;
        for (int i = 0; i < n; ++i) {
            b.move(mv[i]);
            uint64_t c = perft(b, depth - 1);  // root not included in the count
            b.unmove();
            std::printf("%s: %" PRIu64 "\n", toUci(mv[i]).c_str(), c);
            total += c;
        }
        std::printf("Nodes searched: %" PRIu64 "\n",
                    total);  // Stockfish convention, verified empirically
        return 0;
    }

    if (argc == 3 && std::string(argv[1]) == "fen") {
        Board b;
        if (!b.setFen(std::string(argv[2]))) {
            std::fprintf(stderr, "bad FEN\n");
            return 1;
        }
        std::printf("%s\n",
                    b.toFen().c_str());  // parse round-trip check helper
        return 0;
    }

    if (argc == 1) {
        Uci uci;
        uci.loop();
        return 0;
    }

    usage();
    return 1;
}
