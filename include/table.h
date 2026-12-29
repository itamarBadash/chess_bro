#pragma once

#include "types.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>

namespace cb {

enum class Bound : std::uint8_t { None, Upper, Lower, Exact };
struct TableHit {
    Move move;
    int score, eval, depth;
    Bound bound;
};

// Remembers positions already searched. Several threads may probe and store at once. Call resize, clear and newSearch
// only when no search is running.
class Table {
public:
    explicit Table(std::size_t megabytes);
    bool resize(std::size_t megabytes);  // also clears; false if memory ran out, and then the size is 16 MB
    void clear();
    void newSearch();  // makes existing entries one step older
    std::optional<TableHit> probe(std::uint64_t key, int ply) const;
    void store(std::uint64_t key, int ply, Move m, int score, int eval, int depth, Bound b);
    int hashFull() const;  // out of 1000

private:
    // check is key ^ data, so an entry that another thread has half written does not match its key.
    // data, from the lowest bit: move 16, score 16, eval 16, depth 8, bound 2, age 6. 0 means empty.
    struct Entry {
        std::atomic<std::uint64_t> check, data;
    };
    struct alignas(64) Group {
        Entry entries[4];
    };

    Group& groupOf(std::uint64_t key) const;

    std::unique_ptr<Group[]> groups;
    std::size_t groupCount;
    std::uint8_t age = 0;  // only its lowest 6 bits are used
};

}  // namespace cb
