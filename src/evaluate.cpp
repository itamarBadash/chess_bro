#include "evaluate.h"

#include <algorithm>
#include <cstdlib>

namespace cb {
namespace {

constexpr int Value[6] = {100, 320, 330, 500, 900, 0};

// `s` is seen from the piece's own side, so rank 0 is always its home rank.
int squareBonus(PieceType t, Square s, bool opponentHasQueen) {
    const int f = fileOf(s), r = rankOf(s);
    const int centre = 4 - (std::abs(2 * f - 7) + std::abs(2 * r - 7)) / 2;  // -3 in the corners, 3 in the middle
    const bool onDOrE = f == 3 || f == 4;
    switch (t) {
    case Pawn: return 5 * (r - 1) + (r == 6 ? 30 : !onDOrE ? 0 : r == 1 ? -15 : r == 3 || r == 4 ? 15 : 0);
    case Knight: return 10 * centre - (r == 0 ? 10 : 0);
    case Bishop: return 5 * centre - (r == 0 ? 10 : 0);
    case Rook: return r == 6 ? 20 : r == 0 && onDOrE ? 5 : 0;
    case Queen: return 3 * centre;
    default:  // King
        if (!opponentHasQueen) return 10 * centre;
        if (r > 0) return -20 * std::min(r, 3);
        return f == 1 || f == 2 || f == 6 ? 30 : 0;
    }
}

int sideTotal(const Position& pos, Color c) {
    const bool opponentHasQueen = pos.pieces(opposite(c), Queen) != 0;
    int total = 0;
    for (Bitboard left = pos.pieces(c); left;) {
        const Square s = popLowestSquare(left);
        const PieceType t = typeOf(pos.pieceOn(s));
        total += Value[t] + squareBonus(t, c == White ? s : s ^ 56, opponentHasQueen);
    }
    return total;
}

}  // namespace

int evaluate(const Position& pos) {
    const Color us = pos.sideToMove();
    return std::clamp(sideTotal(pos, us) - sideTotal(pos, opposite(us)), -(MateBound - 1), MateBound - 1);
}

}  // namespace cb
