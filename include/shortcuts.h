#pragma once

#include "moveorder.h"
#include "table.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>

// The formulas and numbers of the search. The numbers are first guesses, so they get no mutation run.
namespace cb {

constexpr int HistoryLimit = 16384;

constexpr int historyBonus(int depth) { return std::min(1600, 150 * depth); }

// The closer the value already is to the limit, the less it moves. It never leaves -HistoryLimit to HistoryLimit.
inline void updateHistory(std::int16_t& value, int bonus) {
    value = std::int16_t(value + bonus - value * std::abs(bonus) / HistoryLimit);
}

// So a series of checks ends: with check extensions alone, a line gets at most about twice as long as the root's depth.
// Together with singular extensions, which can come in the same node, it can be about four times.
constexpr bool mayExtend(int ply, int rootDepth) { return ply < 2 * rootDepth; }

// The depth in check. Table has no room for a depth above MaxPly - 1.
constexpr int depthInCheck(int depth, int ply, int rootDepth) {
    return mayExtend(ply, rootDepth) ? std::min(depth + 1, MaxPly - 1) : depth;
}

constexpr bool isMate(int score) { return std::abs(score) >= MateBound; }

// May this node use the shortcuts that can miss something? Only the main line, and so the root, has a window wider than
// one point.
constexpr bool allowsShortcuts(bool inCheck, int alpha, int beta) {
    return !inCheck && beta - alpha == 1 && !isMate(alpha) && !isMate(beta);
}

// Did our evaluation go up since our last move? `before` is what it was then, or NoScore if that is not known: at the
// first two half-moves, and if we were in check.
constexpr bool isImproving(int eval, int before) { return before == NoScore || eval > before; }

// Reverse futility: so far ahead that the opponent will hardly catch up in the depth that is left.
constexpr bool farAhead(int depth, int eval, int beta, bool improving) {
    return depth <= 6 && eval - 80 * (improving ? depth - 1 : depth) >= beta;
}

// Null move: is it worth passing the turn, to see if we still win? Never twice in a row. With only pawns and a king,
// having to move can be a disadvantage, so passing would look too good.
inline bool triesPass(const Position& pos, int depth, int eval, int beta, bool afterPass) {
    const Color us = pos.sideToMove();
    return depth >= 3 && eval >= beta && !afterPass && pos.pieces(us) != (pos.pieces(us, Pawn) | pos.pieces(us, King));
}
constexpr int depthAfterPass(int depth) { return depth - 4 - depth / 4; }  // 0 and below is quiescence

// Late move reduction: good moves come early, so late quiet moves are searched less deeply at first. May this node do
// that? It may on the main line too, where beta can be open.
constexpr bool allowsReduction(bool inCheck, int alpha, int beta, int best) {
    return !inCheck && !isMate(alpha) && (!isMate(beta) || beta == Infinite) && !isMate(best);
}
inline double reduction(int depth, int moveNumber) { return 0.8 + std::log(depth) * std::log(moveNumber) / 2.3; }
// Rounded down. Filled before main() starts, so threads only ever read it.
inline const auto Reductions = [] {
    std::array<std::array<std::uint8_t, 256>, MaxPly> table{};
    for (int depth = 1; depth < MaxPly; ++depth)
        for (int moveNumber = 1; moveNumber < 256; ++moveNumber)
            table[depth][moveNumber] = std::uint8_t(reduction(depth, moveNumber));
    return table;
}();
// The depth for the position after a quiet move, the first time it is searched. It is depth - 1 without a reduction.
// `moveNumber` counts the legal moves from 1.
inline int depthAfterQuiet(int depth, int moveNumber, bool mainLine, bool killer, int history) {
    if (depth < 3 || moveNumber < 4) return depth - 1;
    const int less = Reductions[depth][moveNumber] - mainLine - killer - history / 8192;
    return std::clamp(depth - 1 - less, 1, depth - 1);
}

// Internal reduction: Table has no best move for this node (`known`), so it is not worth all its depth. This holds on
// the main line too, where beta can be open.
constexpr bool bestUnknown(int depth, Move known, bool inCheck, int alpha, int beta) {
    return depth >= 4 && known == Move{} && !inCheck && !isMate(alpha) && (!isMate(beta) || beta == Infinite);
}

// Singular extension: the Table move gets one more half-move if it is much better than all others. Is it worth finding
// out? Only if Table knows its score well enough.
constexpr bool maybeSingular(const TableHit& hit, int depth, int ply, int rootDepth) {
    return ply > 0 && depth >= 8 && mayExtend(ply, rootDepth) && hit.move != Move{} && hit.depth >= depth - 3 &&
           hit.bound != Bound::Upper && !isMate(hit.score);
}
// It is much better if no other move reaches this score, searched with this depth.
constexpr int singularLimit(int score, int depth) { return score - 2 * depth; }
constexpr int singularDepth(int depth) { return (depth - 1) / 2; }

// Late move pruning: after this many quiet moves, the other quiet ones are hardly worth a look. `best` is a mate score
// too while nothing was searched, so the first move is never skipped, and a side that gets mated tries everything.
constexpr bool tooLate(int depth, int quietsSearched, int best, bool improving) {
    return depth <= 5 && quietsSearched >= (4 + depth * depth) / (improving ? 1 : 2) && !isMate(best);
}

// Futility: so far behind that a quiet move will hardly catch up in the depth that is left. `best` is as in tooLate.
constexpr bool tooFarBehind(int depth, int eval, int alpha, int best) {
    return depth <= 6 && eval + 120 + 90 * depth <= alpha && !isMate(best);
}

// Exchange pruning: the worst result of the captures after a move that is still worth a look, for this much depth.
constexpr int exchangeLimit(int depth, bool quiet) { return quiet ? -50 * depth : -20 * depth * depth; }
// `best` is as in tooLate. `m` may still turn out to be illegal.
inline bool losesTooMuch(const Position& pos, Move m, bool quiet, int depth, int best) {
    return depth <= 6 && !isMate(best) && !seeAtLeast(pos, m, exchangeLimit(depth, quiet));
}

struct Window {
    int alpha, beta;
    bool operator==(const Window&) const = default;
};
constexpr Window FullWindow{-Infinite, Infinite};

// Where the root's score is expected: close to the score of the depth before.
constexpr Window firstWindow(int depth, int lastScore) {
    if (depth < 5 || isMate(lastScore)) return FullWindow;
    return {lastScore - 25, lastScore + 25};
}

// The window to try after `score` missed this one: twice as wide, with only the missed side moved.
constexpr Window widened(Window window, int score) {
    const int width = 2 * (window.beta - window.alpha);
    if (score <= window.alpha) return {std::max(window.beta - width, -Infinite), window.beta};
    return {window.alpha, std::min(window.alpha + width, Infinite)};
}

}  // namespace cb
