#pragma once

#include "position.h"

#include <cassert>

namespace cb {

struct MoveList {
    Move moves[256];
    int size = 0;

    void add(Move m) {
        assert(size < 256);
        moves[size++] = m;
    }
};

// Noisy: captures, en passant and promotions to a queen. Quiet: all other moves.
enum class Gen { All, Noisy, Quiet };

// Adds the moves to `out`, always in the same order. Roughly legal: a move may leave the king attacked.
void generate(const Position& pos, Gen kind, MoveList& out);
// Adds only the moves that do not leave the king attacked, in the same order.
void generateLegal(const Position& pos, MoveList& out);
bool isNoisy(const Position& pos, Move m);

// How many positions can be reached in exactly `depth` half-moves.
std::uint64_t perft(const Position& pos, int depth);

}  // namespace cb
