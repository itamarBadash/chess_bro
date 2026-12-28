#pragma once

#include "movegen.h"

namespace cb {

// Gives every move a score, for pickMove. `first` is the move to try first. If it is not in the list, such as
// "no move", it changes nothing. After it come noisy moves, the most promising capture first, then quiet moves.
void scoreMoves(const Position& pos, const MoveList& moves, Move first, int (&scores)[256]);

// Moves the best of the moves from index i on to index i, and returns it. The others keep their order, so of two
// equal moves the one generated first is picked first.
Move pickMove(MoveList& moves, int (&scores)[256], int i);

}  // namespace cb
