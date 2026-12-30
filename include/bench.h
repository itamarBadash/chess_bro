#pragma once

#include "uci.h"

#include <cstdint>

namespace cb {

constexpr int BenchDepth = 10;

// Clears the table, searches a fixed set of positions, and prints how many positions that took and the speed. Returns
// the total, which changes only when search or evaluation behaves differently, or with another size of the table.
std::uint64_t bench(int depth, Table& table, Output& out);

}  // namespace cb
