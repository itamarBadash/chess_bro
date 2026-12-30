#include "moveorder.h"

#include <algorithm>

namespace cb {
namespace {

constexpr int Value[6] = {100, 300, 300, 500, 900, 0};
constexpr int FirstScore = 1 << 30, NoisyScore = 1 << 28, KillerScore = 1 << 27;

// What the move itself wins, before anything takes back.
int gainOf(const Position& pos, Move m) {
    int gain = 0;
    if (m.kind() == EnPassant) gain = Value[Pawn];
    if (pos.pieceOn(m.to()) != NoPiece) gain = Value[typeOf(pos.pieceOn(m.to()))];
    if (m.kind() == Promotion) gain += Value[m.promotion()] - Value[Pawn];
    return gain;
}

// The second part is from 16 * 100 - 5 to 16 * (900 + 800), so it never reaches another group.
int noisyScore(const Position& pos, Move m) {
    return (seeAtLeast(pos, m, 0) ? NoisyScore : -NoisyScore) + 16 * gainOf(pos, m) - typeOf(pos.pieceOn(m.from()));
}

// From -3 * 16384 to 3 * 16384, so it never reaches another group either.
int quietScore(const Position& pos, Move m, const History& history, const FollowUps* const (&followUps)[2]) {
    int score = history[pos.sideToMove()][m.from()][m.to()];
    for (const FollowUps* part : followUps)
        if (part) score += (*part)[pos.pieceOn(m.from())][m.to()];
    return score;
}

}  // namespace

void scoreMoves(const Position& pos, const MoveList& moves, Move first, const Move (&killers)[2],
                const History& history, const FollowUps* const (&followUps)[2], int (&scores)[256]) {
    for (int i = 0; i < moves.size; ++i) {  // "<=" would only fill one more score, which nothing reads
        const Move m = moves.moves[i];
        scores[i] = m == first        ? FirstScore
                    : isNoisy(pos, m) ? noisyScore(pos, m)
                    : m == killers[0] ? KillerScore + 1
                    : m == killers[1] ? KillerScore
                                      : quietScore(pos, m, history, followUps);
    }
}

Move pickMove(MoveList& moves, int (&scores)[256], int i) {
    const auto best = std::max_element(scores + i, scores + moves.size) - scores;
    std::rotate(moves.moves + i, moves.moves + best, moves.moves + best + 1);
    std::rotate(scores + i, scores + best, scores + best + 1);
    return moves.moves[i];
}

bool seeAtLeast(const Position& pos, Move m, int threshold) {
    const Square to = m.to();
    const Color us = pos.sideToMove();
    int won = gainOf(pos, m);  // by us, so far
    int atRisk = Value[m.kind() == Promotion ? m.promotion() : typeOf(pos.pieceOn(m.from()))];  // the piece on `to`
    if (won < threshold) return false;
    if (won - atRisk >= threshold) return true;

    Bitboard occupied = pos.occupied() ^ bit(m.from());
    if (m.kind() == EnPassant) occupied ^= bit(to ^ 8);
    // Each capture turns the result around: `side` loses if it cannot capture, and wins if losing the capturing
    // piece as well would not turn it back. A pawn that captures on the last rank stays a pawn.
    for (Color side = opposite(us);; side = opposite(side)) {
        const Bitboard attackers = pos.attackersTo(to, occupied) & occupied & pos.pieces(side);
        if (!attackers) return side != us;
        int type = Pawn;
        while (!(attackers & pos.pieces(side, PieceType(type)))) ++type;
        occupied ^= bit(lowestSquare(attackers & pos.pieces(side, PieceType(type))));
        if (type == King && (pos.attackersTo(to, occupied) & occupied & pos.pieces(opposite(side)))) return side != us;

        won += side == us ? atRisk : -atRisk;
        atRisk = Value[type];
        if (side == us && won - atRisk >= threshold) return true;
        if (side != us && won + atRisk < threshold) return false;
    }
}

}  // namespace cb
