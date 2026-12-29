#include "table.h"

#include <cassert>
#include <limits>
#include <new>

namespace cb {
namespace {

constexpr auto relaxed = std::memory_order_relaxed;

Move moveIn(std::uint64_t data) { return {std::uint16_t(data)}; }
int depthIn(std::uint64_t data) { return std::uint8_t(data >> 48); }

}  // namespace

Table::Table(std::size_t megabytes) { resize(megabytes); }

bool Table::resize(std::size_t megabytes) {
    assert(megabytes > 0);
    groups.reset();  // first, so that the old and the new table never exist at once
    groupCount = megabytes * 1024 * 1024 / sizeof(Group);
    groups.reset(new (std::nothrow) Group[groupCount]);
    if (groups) return true;
    groupCount = 16 * 1024 * 1024 / sizeof(Group);
    groups.reset(new Group[groupCount]);  // without even 16 MB the program cannot go on
    return false;
}

void Table::clear() {
    for (std::size_t i = 0; i < groupCount; ++i)
        for (Entry& e : groups[i].entries) e.data.store(0, relaxed);
}

void Table::newSearch() { ++age; }

Table::Group& Table::groupOf(std::uint64_t key) const {
    return groups[std::size_t(static_cast<unsigned __int128>(key) * groupCount >> 64)];
}

std::optional<TableHit> Table::probe(std::uint64_t key, int ply) const {
    for (const Entry& e : groupOf(key).entries) {
        const std::uint64_t data = e.data.load(relaxed);
        if ((e.check.load(relaxed) ^ data) != key || data == 0) continue;
        int score = std::int16_t(data >> 16);
        if (score >= MateBound) score -= ply;
        else if (score <= -MateBound) score += ply;
        return TableHit{moveIn(data), score, std::int16_t(data >> 32), depthIn(data), Bound(data >> 56 & 3)};
    }
    return std::nullopt;
}

void Table::store(std::uint64_t key, int ply, Move m, int score, int eval, int depth, Bound b) {
    assert(depth >= 0 && depth <= 127 && b != Bound::None);
    Entry* target = nullptr;
    int lowest = std::numeric_limits<int>::max();
    for (Entry& e : groupOf(key).entries) {
        const std::uint64_t old = e.data.load(relaxed);
        const int ageDifference = (age - int(old >> 58)) & 63;
        if ((e.check.load(relaxed) ^ old) == key) {
            if (ageDifference == 0 && depthIn(old) >= depth + 4 && b != Bound::Exact) return;
            if (m.raw == 0) m = moveIn(old);
            target = &e;
            break;
        }
        const int value = old == 0 ? std::numeric_limits<int>::min() : depthIn(old) - 8 * ageDifference;
        if (value < lowest) {
            lowest = value;
            target = &e;
        }
    }

    // Mate scores are stored as the distance from this position, not from the root.
    if (score >= MateBound) score += ply;
    else if (score <= -MateBound) score -= ply;

    const std::uint64_t data = std::uint64_t{m.raw} | std::uint64_t{std::uint16_t(score)} << 16 |
                               std::uint64_t{std::uint16_t(eval)} << 32 | std::uint64_t(depth) << 48 |
                               std::uint64_t(b) << 56 | std::uint64_t{age} << 58;
    target->check.store(key ^ data, relaxed);
    target->data.store(data, relaxed);
}

int Table::hashFull() const {
    int used = 0;
    for (int i = 0; i < 250; ++i)  // 1000 entries are enough to go by
        for (const Entry& e : groups[i].entries) used += e.data.load(relaxed) != 0;
    return used;
}

}  // namespace cb
