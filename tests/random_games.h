#pragma once

#include "movegen.h"

#include <cctype>
#include <iterator>
#include <sstream>
#include <string>

namespace cb {

// Plays the same random games every time, and calls visit(before, move, after) for each move.
// Test "random games" in test_position.cpp checks that every special kind of move occurs in them.
template <typename Visit>
void playRandomGames(Visit visit) {
    SplitMix64 random{1};
    for (int game = 0; game < 180; ++game) {
        constexpr const char* Starts[] = {
            "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
            "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
            "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R b KQkq - 0 1",
            "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
            "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
            "4k3/p1p1p1p1/8/1P1P1P1P/1p1p1p1p/8/P1P1P1P1/4K3 w - - 0 1",
            "r3k2r/p6p/8/8/8/8/P6P/R3K2R w KQkq - 0 1",
            "r3k2r/1P4P1/8/8/8/8/1p4p1/R3K2R w KQkq - 0 1",
            "r3k2r/1P4P1/8/8/8/8/1p4p1/R3K2R b KQkq - 0 1",
        };
        std::string error;
        Position pos = Position::fromFen(Starts[game % std::size(Starts)], error).value();
        for (int ply = 0; ply < 40; ++ply) {
            MoveList moves;
            generateLegal(pos, moves);
            if (moves.size == 0) break;
            const Move m = moves.moves[random.next() % std::uint64_t(moves.size)];
            const Position before = pos;
            pos.play(m);
            visit(before, m, pos);
        }
    }
}

// The same position seen from the other side: colours, castling rights and en passant square all swapped.
inline Position swapColors(const Position& pos) {
    std::istringstream fen(pos.toFen());
    std::string board, side, castling, ep, counters;
    fen >> board >> side >> castling >> ep;
    std::getline(fen, counters);

    std::istringstream ranks(board);
    std::string swapped;
    for (std::string rank; std::getline(ranks, rank, '/');) swapped = rank + (swapped.empty() ? "" : "/") + swapped;
    for (std::string* text : {&swapped, &castling})
        for (char& c : *text) c = char(std::isupper(c) ? std::tolower(c) : std::toupper(c));
    if (ep != "-") ep[1] = ep[1] == '3' ? '6' : '3';

    std::string error;
    return Position::fromFen(swapped + (side == "w" ? " b " : " w ") + castling + ' ' + ep + counters, error).value();
}

}  // namespace cb
