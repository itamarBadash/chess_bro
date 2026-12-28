#pragma once

#include <cstdint>

namespace cb {

// After softMs, do not start another depth. At hardMs, stop in the middle.
struct Budget {
    std::int64_t softMs, hardMs;
};

// For a game clock. movesToGo is 0 if the app did not send it.
Budget timeBudget(std::int64_t timeMs, std::int64_t incMs, int movesToGo);

// For a fixed time per move.
Budget moveTimeBudget(std::int64_t moveTimeMs);

}  // namespace cb
