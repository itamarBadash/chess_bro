#include "bench.h"

#include "search.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <string>

namespace cb {

constexpr const char* Positions[] = {
    "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
    "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
    "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
    "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
    "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
    "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",
    "r1bqkbnr/pppp1ppp/2n5/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R b KQkq - 3 3",
    "rnbqkb1r/pp2pppp/3p1n2/8/3NP3/2N5/PPP2PPP/R1BQKB1R b KQkq - 2 5",
    "4rrk1/pp3ppp/2p5/3q4/3P4/2P2Q2/PP3PPP/4RRK1 w - - 0 20",
    "2rq1rk1/pb1nbppp/1p2pn2/2pp4/2PP4/1PN1PN2/PB2BPPP/2RQ1RK1 w - - 0 11",
    "8/8/4kpp1/3p4/3P1PP1/4K3/8/8 w - - 0 40",
    "8/5k2/3p4/1p1Pp3/pP2Pp2/P4P2/8/6K1 b - - 0 1",
    "8/8/8/4k3/8/8/4P3/4K3 w - - 0 1",
    "3r2k1/pp3pp1/2p1n2p/4P3/1P3P2/P3B1P1/6KP/3R4 w - - 0 28",
};

std::uint64_t bench(int depth, Table& table, Output& out) {
    table.clear();
    const auto searcher = std::make_unique<Searcher>(table);
    searcher->newGame();
    Limits limits;
    limits.depth = depth;
    const std::atomic<bool> stop = false;

    const auto begin = std::chrono::steady_clock::now();
    std::uint64_t total = 0;
    for (const char* fen : Positions) {
        std::string error;
        total += searcher->run(*Position::fromFen(fen, error), {}, limits, stop, [](const SearchInfo&) {}).nodes;
    }
    const std::chrono::duration<double> seconds = std::chrono::steady_clock::now() - begin;
    out.line("Bench: " + std::to_string(total));
    out.line("Speed: " + std::to_string(std::uint64_t(double(total) / std::max(seconds.count(), 1e-6))));
    return total;
}

}  // namespace cb
