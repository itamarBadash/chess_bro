#include "timebudget.h"

#include <algorithm>

namespace cb {
namespace {

// The time without a margin of 30 ms. A negative time comes out the same as 0.
std::int64_t withoutMargin(std::int64_t timeMs) { return std::max<std::int64_t>(1, timeMs - 30); }

}  // namespace

Budget timeBudget(std::int64_t timeMs, std::int64_t incMs, int movesToGo) {
    const std::int64_t usable = withoutMargin(timeMs);
    const std::int64_t share = usable / (movesToGo > 0 ? std::min(movesToGo, 40) : 25);
    const std::int64_t base = share + incMs * 3 / 4;
    const std::int64_t ceiling = movesToGo == 1 ? usable * 9 / 10 : usable / 2;
    const std::int64_t hard = std::max<std::int64_t>(1, std::min(base * 5 / 2, ceiling));
    const std::int64_t soft = std::max<std::int64_t>(1, std::min(base * 3 / 5, hard));
    return {soft, hard};
}

Budget moveTimeBudget(std::int64_t moveTimeMs) {
    const std::int64_t limit = withoutMargin(moveTimeMs);
    return {limit, limit};
}

}  // namespace cb
