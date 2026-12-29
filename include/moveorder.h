#pragma once

#include "movegen.h"

namespace cb {

// Gives every move a score, for pickMove. `first` is the move to try first. After it come noisy moves, the most
// promising capture first, then the two killers, then other quiet moves. If `first` or a killer is not in the list,
// such as "no move", it changes nothing.
void scoreMoves(const Position& pos, const MoveList& moves, Move first, const Move (&killers)[2], int (&scores)[256]);

// Moves the best of the moves from index i on to index i, and returns it. The others keep their order, so of two
// equal moves the one generated first is picked first.
Move pickMove(MoveList& moves, int (&scores)[256], int i);

// Does this legal move win at least `threshold` centipawns in the captures that can follow on its target square?
// Both sides always capture with their least valuable piece, and stop when going on would lose. Pins are ignored.
bool seeAtLeast(const Position& pos, Move m, int threshold);

}  // namespace cb
