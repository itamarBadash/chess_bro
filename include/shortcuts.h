#pragma once

#include "types.h"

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

// The depth in check. A line can only get about twice as long as the root's depth, so a series of checks ends. Table has
// no room for a depth above MaxPly - 1.
constexpr int depthInCheck(int depth, int ply, int rootDepth) {
    return ply < 2 * rootDepth ? std::min(depth + 1, MaxPly - 1) : depth;
}

}  // namespace cb
