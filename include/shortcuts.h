#pragma once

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

}  // namespace cb
