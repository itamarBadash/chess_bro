#pragma once

#include "uci.h"

#include <cstdint>

namespace cb {

constexpr int BenchDepth = 5;

// Searches a fixed set of positions, and prints how many positions that took and the speed. Returns the total, which
// changes only when search or evaluation behaves differently.
std::uint64_t bench(int depth, Output& out);

}  // namespace cb
