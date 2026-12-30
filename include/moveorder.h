#pragma once

#include "movegen.h"

#include <cstdint>

namespace cb {

// How well quiet moves did elsewhere in the search, by colour, from and to. From -16384 to 16384.
using History = std::int16_t[2][64][64];

// The same after one certain move, by piece and target. And one of those for each move, by its piece and target.
using FollowUps = std::int16_t[12][64];
using ContinuationHistory = FollowUps[12][64];

// Gives every move a score, for pickMove. `first` is the move to try first. After it come noisy moves, the most
// promising capture first, then the two killers, then other quiet moves, the best history first, and last the noisy
// moves that lose material. Of the noisy moves, only those have a score below 0. If `first` or a killer is not in the
// list, such as "no move", it changes nothing. `followUps` is for the last move and the one before it, and counts as
// much as `history`. Null adds nothing.
void scoreMoves(const Position& pos, const MoveList& moves, Move first, const Move (&killers)[2],
                const History& history, const FollowUps* const (&followUps)[2], int (&scores)[256]);

// Moves the best of the moves from index i on to index i, and returns it. The others keep their order, so of two
// equal moves the one generated first is picked first.
Move pickMove(MoveList& moves, int (&scores)[256], int i);

// Does this legal move win at least `threshold` centipawns in the captures that can follow on its target square?
// Both sides always capture with their least valuable piece, and stop when going on would lose. Pins are ignored.
bool seeAtLeast(const Position& pos, Move m, int threshold);

}  // namespace cb
