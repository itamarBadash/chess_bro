#pragma once

#include "position.h"

#include <algorithm>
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

// The depth in check. A line can only get about twice as long as the root's depth, so a series of checks ends. Table
// has no room for a depth above MaxPly - 1.
constexpr int depthInCheck(int depth, int ply, int rootDepth) {
    return ply < 2 * rootDepth ? std::min(depth + 1, MaxPly - 1) : depth;
}

constexpr bool isMate(int score) { return std::abs(score) >= MateBound; }

// May this node use the shortcuts that can miss something? Only the main line, and so the root, has a window wider than
// one point.
constexpr bool allowsShortcuts(bool inCheck, int alpha, int beta) {
    return !inCheck && beta - alpha == 1 && !isMate(alpha) && !isMate(beta);
}

// Reverse futility: so far ahead that the opponent will hardly catch up in the depth that is left.
constexpr bool farAhead(int depth, int eval, int beta) { return depth <= 6 && eval - 80 * depth >= beta; }

// Null move: is it worth passing the turn, to see if we still win? Never twice in a row. With only pawns and a king,
// having to move can be a disadvantage, so passing would look too good.
inline bool triesPass(const Position& pos, int depth, int eval, int beta, bool afterPass) {
    const Color us = pos.sideToMove();
    return depth >= 3 && eval >= beta && !afterPass && pos.pieces(us) != (pos.pieces(us, Pawn) | pos.pieces(us, King));
}
constexpr int depthAfterPass(int depth) { return depth - 4 - depth / 4; }  // 0 and below is quiescence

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
