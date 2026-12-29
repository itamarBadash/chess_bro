#include "table.h"

#include <doctest/doctest.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <new>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace cb;

static std::string text(const std::optional<TableHit>& hit) {
    if (!hit) return "miss";
    return "move " + std::to_string(hit->move.raw) + ", score " + std::to_string(hit->score) + ", eval " +
           std::to_string(hit->eval) + ", depth " + std::to_string(hit->depth) + ", bound " +
           std::to_string(int(hit->bound));
}

// ThreadSanitizer does not allow replacing its allocation functions. Under it, only the suite "threads" is run anyway.
#if !__has_feature(thread_sanitizer)

// Only Table allocates arrays with a special alignment, so these functions see its memory and nothing else. Tests use
// them to look at the raw entries, and to decide how much memory there is. They expect one Table at a time.
// test_uci.cpp uses the first two as well.
std::atomic<std::size_t> memoryLimit{std::numeric_limits<std::size_t>::max()}, memoryUsed{0};
static std::atomic<void*> memory{nullptr};

void* operator new[](std::size_t size, std::align_val_t align, const std::nothrow_t&) noexcept {
    if (size > memoryLimit - memoryUsed) return nullptr;
    memory = ::operator new(size, align, std::nothrow);
    if (memory) memoryUsed += size;
    return memory;
}
void* operator new[](std::size_t size, std::align_val_t align) {
    if (void* p = ::operator new[](size, align, std::nothrow)) return p;
    throw std::bad_alloc();
}
void operator delete[](void* p, std::align_val_t align) noexcept {
    if (p) memoryUsed = 0;
    ::operator delete(p, align);
}

TEST_SUITE_BEGIN("table");

constexpr std::size_t MB = 1024 * 1024;
constexpr Move NoMove{0};
constexpr Move SomeMove = makeMove(12, 28);

// The raw entries, two numbers each: check, then data.
static std::atomic<std::uint64_t>& raw(std::size_t entry, int half) {
    return static_cast<std::atomic<std::uint64_t>*>(memory.load())[entry * 2 + half];
}

// In a table of 1 MB, all keys below 2^50 are in the first group. Tests with small keys use that.
static void storeDepth(Table& table, std::uint64_t key, int depth, Bound bound = Bound::Lower) {
    table.store(key, 0, SomeMove, int(key), 0, depth, bound);
}

// The depths found for keys 1 to 6, with "-" for a miss.
static std::string depths(const Table& table) {
    std::string found;
    for (std::uint64_t key = 1; key <= 6; ++key) {
        const auto hit = table.probe(key, 0);
        found += (key > 1 ? " " : "") + (hit ? std::to_string(hit->depth) : "-");
    }
    return found;
}

TEST_CASE("every field comes back, at its lowest and highest value") {
    Table table(1);
    std::uint64_t key = 0;
    for (int move : {0, 1, 0xFFFF})
        for (int score : {-Mate, -1, 0, 1, Mate})
            for (int eval : {-(MateBound - 1), -1, 0, 1, MateBound - 1, NoScore})
                for (int depth : {0, 1, 127})
                    for (Bound bound : {Bound::Upper, Bound::Lower, Bound::Exact}) {
                        const TableHit stored{Move{std::uint16_t(move)}, score, eval, depth, bound};
                        table.store(key, 0, stored.move, score, eval, depth, bound);
                        CHECK(text(table.probe(key, 0)) == text(stored));
                        ++key;
                        table.newSearch();  // so that every age is used too
                    }
}

TEST_CASE("an entry has the layout from the design") {
    Table table(1);
    for (int i = 0; i < 5; ++i) table.newSearch();
    table.store(0x123456789ABC, 0, Move{0xABCD}, -2, 0x1234, 0x56, Bound::Exact);
    CHECK(raw(0, 1) == 0x17561234FFFEABCD);  // age 5 and bound 3 make the 0x17
    CHECK(raw(0, 0) == (0x123456789ABC ^ 0x17561234FFFEABCD));
}

TEST_CASE("a different key in the same group misses") {
    Table table(1);
    CHECK(text(table.probe(0, 0)) == "miss");  // an empty entry looks like key 0
    CHECK(text(table.probe(1, 0)) == "miss");
    for (std::uint64_t key : {1, 2, 3, 4}) storeDepth(table, key, 10);
    CHECK(depths(table) == "10 10 10 10 - -");
    CHECK(text(table.probe(0, 0)) == "miss");
}

TEST_CASE("mate scores are counted from the stored position, normal scores stay the same") {
    struct Case {
        int score, storePly, probePly, expected;
    };
    const Case cases[] = {
        {Mate - 9, 5, 5, Mate - 9},
        {Mate - 9, 5, 2, Mate - 6},  // mate in 4 half-moves from here, wherever "here" is
        {Mate - 9, 5, 20, Mate - 24},
        {Mate - MaxPly, MaxPly, 0, Mate},
        {MateBound, 0, 3, MateBound - 3},
        {MateBound, 3, 0, MateBound + 3},
        {MateBound - 1, 3, 0, MateBound - 1},
        {MateBound - 1, 0, 3, MateBound - 1},
        {500, 3, 40, 500},
        {0, 3, 40, 0},
    };
    Table table(1);
    for (const Case& c : cases)
        for (int sign : {1, -1}) {
            table.store(7, c.storePly, SomeMove, sign * c.score, 0, 1, Bound::Exact);
            const auto hit = table.probe(7, c.probePly);
            REQUIRE(hit.has_value());
            CHECK(hit->score == sign * c.expected);
        }
}

TEST_CASE("the same key is replaced, unless the entry is from this search, 4 deeper and the new bound is not exact") {
    Table table(1);
    for (int age = 0; age < 70; ++age) {  // the age wraps round on the way
        CAPTURE(age);
        table.clear();
        storeDepth(table, 1, 20);
        storeDepth(table, 1, 17);
        CHECK(depths(table) == "17 - - - - -");
        storeDepth(table, 1, 13);
        CHECK(depths(table) == "17 - - - - -");
        storeDepth(table, 1, 13, Bound::Upper);
        CHECK(depths(table) == "17 - - - - -");
        storeDepth(table, 1, 13, Bound::Exact);
        CHECK(depths(table) == "13 - - - - -");
        table.newSearch();
        storeDepth(table, 1, 2);
        CHECK(depths(table) == "2 - - - - -");
    }
}

TEST_CASE("the same key goes before an empty entry and before the least valuable one") {
    Table table(1);
    storeDepth(table, 1, 5);
    storeDepth(table, 2, 30);
    storeDepth(table, 2, 31);
    storeDepth(table, 3, 32);
    storeDepth(table, 4, 33);
    CHECK(depths(table) == "5 31 32 33 - -");
    storeDepth(table, 4, 34);
    CHECK(depths(table) == "5 31 32 34 - -");
}

TEST_CASE("an empty entry goes before a used one, however old and shallow") {
    Table table(1);
    storeDepth(table, 1, 0);
    for (int i = 0; i < 63; ++i) table.newSearch();
    storeDepth(table, 2, 20);
    storeDepth(table, 3, 20);
    storeDepth(table, 4, 20);
    CHECK(depths(table) == "0 20 20 20 - -");
    storeDepth(table, 5, 20);
    CHECK(depths(table) == "- 20 20 20 20 -");
}

TEST_CASE("in a full group the lowest depth - 8 * age difference is replaced") {
    Table table(1);
    for (int age = 0; age < 70; ++age) {  // the age wraps round on the way
        CAPTURE(age);
        table.clear();
        storeDepth(table, 1, 40);
        storeDepth(table, 2, 27);
        table.newSearch();
        storeDepth(table, 3, 21);
        table.newSearch();
        storeDepth(table, 4, 12);  // now worth 40 - 16 = 24, 27 - 16 = 11, 21 - 8 = 13 and 12
        storeDepth(table, 5, 14);
        CHECK(depths(table) == "40 - 21 12 14 -");
        storeDepth(table, 6, 50);
        CHECK(depths(table) == "40 - 21 - 14 50");
        storeDepth(table, 2, 50);
        CHECK(depths(table) == "40 50 - - 14 50");
    }
}

TEST_CASE("of equally valuable entries the first is replaced") {
    Table table(1);
    for (std::uint64_t key : {1, 2, 3, 4, 5}) storeDepth(table, key, 10);
    CHECK(depths(table) == "- 10 10 10 10 -");
}

TEST_CASE("without a new move, the old move for the same key is kept") {
    Table table(1);
    table.store(1, 0, SomeMove, 10, 20, 5, Bound::Lower);
    table.store(1, 0, NoMove, 11, 21, 6, Bound::Upper);
    CHECK(text(table.probe(1, 0)) == text(TableHit{SomeMove, 11, 21, 6, Bound::Upper}));
    table.store(1, 0, makeMove(1, 18), 12, 22, 7, Bound::Lower);
    CHECK(text(table.probe(1, 0)) == text(TableHit{makeMove(1, 18), 12, 22, 7, Bound::Lower}));

    for (std::uint64_t key : {2, 3, 4}) storeDepth(table, key, 20);
    table.store(5, 0, NoMove, 13, 23, 8, Bound::Upper);  // takes the place of key 1, but not its move
    CHECK(text(table.probe(5, 0)) == text(TableHit{NoMove, 13, 23, 8, Bound::Upper}));
}

TEST_CASE("an entry with one flipped bit misses") {
    Table table(1);
    table.store(1, 0, SomeMove, 100, -50, 9, Bound::Exact);
    for (int half : {0, 1})
        for (int i = 0; i < 64; ++i) {
            CAPTURE(half);
            CAPTURE(i);
            raw(0, half) ^= std::uint64_t{1} << i;
            CHECK(text(table.probe(1, 0)) == "miss");
            raw(0, half) ^= std::uint64_t{1} << i;
            CHECK(text(table.probe(1, 0)) != "miss");
        }
}

TEST_CASE("clear empties the table") {
    Table table(1);
    for (std::uint64_t key : {1, 2, 3, 4, ~0}) storeDepth(table, key, 10);
    table.clear();
    CHECK(depths(table) == "- - - - - -");
    CHECK(text(table.probe(~std::uint64_t{0}, 0)) == "miss");
    table.store(1, 0, NoMove, 0, 0, 1, Bound::Upper);
    CHECK(text(table.probe(1, 0)) == text(TableHit{NoMove, 0, 0, 1, Bound::Upper}));  // the old move is gone too
}

TEST_CASE("resize empties the table, and every size uses all of its memory") {
    Table table(2);
    for (std::size_t megabytes : {1, 3}) {
        CAPTURE(megabytes);
        storeDepth(table, 1, 10);
        CHECK(table.resize(megabytes));
        CHECK(text(table.probe(1, 0)) == "miss");
        CHECK(memoryUsed == megabytes * MB);
        CHECK(reinterpret_cast<std::uintptr_t>(memory.load()) % 64 == 0);

        // Group g holds the keys from g * 2^64 / groupCount up to where the next group starts.
        const std::size_t groupCount = megabytes * MB / 64;
        const auto firstKey = [&](std::size_t g) {
            return std::uint64_t(((static_cast<unsigned __int128>(g) << 64) + groupCount - 1) / groupCount);
        };
        int wrong = 0;
        for (std::size_t g = 0; g < groupCount; ++g) {
            const std::uint64_t first = firstKey(g), last = firstKey(g + 1) - 1;
            const std::uint64_t keys[] = {first, first + 1, last - 1, last};
            for (std::uint64_t key : keys) table.store(key, 0, SomeMove, 1, 2, 3, Bound::Exact);
            for (std::size_t i = 0; i < 4; ++i) wrong += (raw(g * 4 + i, 0) ^ raw(g * 4 + i, 1)) != keys[i];
        }
        CHECK(wrong == 0);
    }
}

TEST_CASE("resize frees the old memory first, and falls back to 16 MB if there is not enough") {
    memoryLimit = 24 * MB;
    {
        Table table(20);
        CHECK(memoryUsed == 20 * MB);
        CHECK(table.resize(24));  // does not fit beside the old 20
        CHECK(memoryUsed == 24 * MB);
        CHECK_FALSE(table.resize(25));
        CHECK(memoryUsed == 16 * MB);
        storeDepth(table, ~std::uint64_t{0}, 10);  // in the very last group
        CHECK((raw(16 * MB / 16 - 4, 0) ^ raw(16 * MB / 16 - 4, 1)) == ~std::uint64_t{0});
    }
    {
        Table table(25);
        CHECK(memoryUsed == 16 * MB);
    }
    memoryLimit = std::numeric_limits<std::size_t>::max();
}

TEST_CASE("hashFull counts used entries in thousandths") {
    Table table(1);
    const auto fill = [&](std::uint64_t fromGroup, std::uint64_t toGroup) {
        for (std::uint64_t g = fromGroup; g < toGroup; ++g)
            for (std::uint64_t i = 0; i < 4; ++i) table.store(g << 50 | i, 0, NoMove, 0, 0, 0, Bound::Upper);
    };
    CHECK(table.hashFull() == 0);
    storeDepth(table, 0, 0);
    CHECK(table.hashFull() == 1);
    fill(0, 125);
    CHECK(table.hashFull() == 500);
    fill(125, 249);
    CHECK(table.hashFull() == 996);
    fill(249, 16384);
    CHECK(table.hashFull() == 1000);
    table.newSearch();
    CHECK(table.hashFull() == 1000);  // older entries still count
    table.clear();
    CHECK(table.hashFull() == 0);
}

TEST_SUITE_END();

#endif

TEST_SUITE_BEGIN("threads");

TEST_CASE("threads that share a few groups only find what some thread stored") {
    Table table(1);
    // Everything in an entry follows from its key and its move, so a mix of two entries shows.
    const auto entryFor = [](std::uint64_t key, Move move) {
        SplitMix64 random{key << 16 | move.raw};
        const std::uint64_t r = random.next();
        return TableHit{move, int(r % 20001) - 10000, int(r >> 16 & 0x3FFF), int(r >> 32 & 127),
                        Bound(1 + (r >> 40) % 3)};
    };
    std::atomic<int> hits{0}, wrong{0};
    std::vector<std::thread> threads;
    for (std::uint64_t seed = 0; seed < 4; ++seed)
        threads.emplace_back([&, seed] {
            SplitMix64 random{seed};
            for (int i = 0; i < 200000; ++i) {
                const std::uint64_t r = random.next();
                const std::uint64_t key = (r & 3) << 50 | (r >> 2 & 7);  // 8 keys in each of 4 groups
                if (r >> 5 & 1) {
                    const TableHit e = entryFor(key, Move{std::uint16_t(1 + (r >> 6 & 1023))});
                    table.store(key, 0, e.move, e.score, e.eval, e.depth, e.bound);
                } else if (const auto hit = table.probe(key, 0)) {
                    ++hits;
                    if (text(hit) != text(entryFor(key, hit->move))) ++wrong;
                }
            }
        });
    for (std::thread& t : threads) t.join();
    CHECK(hits > 1000);
    CHECK(wrong == 0);
}

TEST_SUITE_END();
