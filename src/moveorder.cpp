#include "moveorder.h"

#include <algorithm>

namespace cb {
namespace {

constexpr int Value[6] = {100, 300, 300, 500, 900, 0};
constexpr int FirstScore = 1 << 30;  // noisy scores are only from 16 * 100 - 5 to 16 * (900 + 800)

// Always above 0, the score of a quiet move.
int noisyScore(const Position& pos, Move m) {
    int gain = 0;
    if (m.kind() == EnPassant) gain = Value[Pawn];
    if (pos.pieceOn(m.to()) != NoPiece) gain = Value[typeOf(pos.pieceOn(m.to()))];
    if (m.kind() == Promotion) gain += Value[m.promotion()] - Value[Pawn];
    return 16 * gain - typeOf(pos.pieceOn(m.from()));
}

}  // namespace

void scoreMoves(const Position& pos, const MoveList& moves, Move first, int (&scores)[256]) {
    for (int i = 0; i < moves.size; ++i) {  // "<=" would only fill one more score, which nothing reads
        const Move m = moves.moves[i];
        scores[i] = m == first ? FirstScore : isNoisy(pos, m) ? noisyScore(pos, m) : 0;
    }
}

Move pickMove(MoveList& moves, int (&scores)[256], int i) {
    const auto best = std::max_element(scores + i, scores + moves.size) - scores;
    std::rotate(moves.moves + i, moves.moves + best, moves.moves + best + 1);
    std::rotate(scores + i, scores + best, scores + best + 1);
    return moves.moves[i];
}

}  // namespace cb
