#include "timebudget.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <limits>
#include <string>

using namespace cb;

TEST_SUITE_BEGIN("timebudget");

static std::string text(Budget b) {
    return "soft " + std::to_string(b.softMs) + ", hard " + std::to_string(b.hardMs);
}

TEST_CASE("a normal case, worked out by hand") {
    // 60000 usable / 25 = 2400, + 750 = 3150. Soft is 3/5 of that, hard 5/2.
    CHECK(text(timeBudget(60030, 1000, 0)) == "soft 1890, hard 7875");
}

TEST_CASE("movestogo shares the clock over that many moves, but never over more than 40") {
    CHECK(text(timeBudget(60030, 1000, 10)) == "soft 4050, hard 16875");  // 60000 / 10 + 750 = 6750
    CHECK(text(timeBudget(60030, 1000, 39)) == "soft 1372, hard 5720");   // 60000 / 39 + 750 = 2288
    CHECK(text(timeBudget(60030, 1000, 40)) == "soft 1350, hard 5625");   // 60000 / 40 + 750 = 2250
    CHECK(text(timeBudget(60030, 1000, 41)) == "soft 1350, hard 5625");
    CHECK(text(timeBudget(60030, 1000, -1)) == "soft 1890, hard 7875");  // counts as not sent
}

// Calls check(time, increment, movesToGo), with times in rising order: every millisecond at first, then growing steps.
template <typename Check>
static void forManyClocks(Check check) {
    for (int movesToGo = 0; movesToGo <= 50; ++movesToGo)
        for (std::int64_t inc : {0, 1, 2, 3, 10, 40, 100, 1000, 5000, 60000}) {
            for (std::int64_t time = -100; time < 3600000; time += 1 + std::max<std::int64_t>(0, time - 200) / 10)
                check(time, inc, movesToGo);
            check(3600000, inc, movesToGo);
        }
}

TEST_CASE("1 <= soft <= hard <= the clock without its margin") {
    forManyClocks([](std::int64_t time, std::int64_t inc, int movesToGo) {
        const Budget budget = timeBudget(time, inc, movesToGo);
        CAPTURE(time);
        CAPTURE(inc);
        CAPTURE(movesToGo);
        REQUIRE(1 <= budget.softMs);
        REQUIRE(budget.softMs <= budget.hardMs);
        REQUIRE(budget.hardMs <= std::max<std::int64_t>(1, time - 30));
    });
}

TEST_CASE("each step multiplies first and then rounds down") {
    // 60020 / 25 = 2400, + 1002 * 3 / 4 = 751, makes 3151. 3151 * 3 / 5 = 1890, 3151 * 5 / 2 = 7877.
    CHECK(text(timeBudget(60050, 1002, 0)) == "soft 1890, hard 7877");
    // 60004 usable, for one move. 60004 * 3 / 5 = 36002, 60004 * 9 / 10 = 54003.
    CHECK(text(timeBudget(60034, 0, 1)) == "soft 36002, hard 54003");
    // 1001 usable, and half of that is the limit for both.
    CHECK(text(timeBudget(1031, 10000, 0)) == "soft 500, hard 500");
}

TEST_CASE("no move may use more than half the clock, unless it is the last before new time") {
    CHECK(text(timeBudget(60030, 1000, 5)) == "soft 7650, hard 30000");  // 60000 / 5 + 750 = 12750, times 5/2 is more
    CHECK(text(timeBudget(1030, 10000, 0)) == "soft 500, hard 500");     // here soft is held back too
}

TEST_CASE("more time never gives a smaller budget") {
    Budget last{};
    forManyClocks([&](std::int64_t time, std::int64_t inc, int movesToGo) {
        const Budget budget = timeBudget(time, inc, movesToGo);
        CAPTURE(time);
        CAPTURE(inc);
        CAPTURE(movesToGo);
        if (time > -100) {  // the first time of each run has nothing before it
            REQUIRE(budget.softMs >= last.softMs);
            REQUIRE(budget.hardMs >= last.hardMs);
        }
        last = budget;
    });
}

TEST_CASE("the last move before new time may use most of the clock") {
    CHECK(text(timeBudget(60030, 0, 1)) == "soft 36000, hard 54000");
    CHECK(text(timeBudget(60030, 60000, 1)) == "soft 54000, hard 54000");
    CHECK(text(timeBudget(60030, 0, 2)) == "soft 18000, hard 30000");  // two moves left: the usual half
}

TEST_CASE("the largest and smallest values that UCI passes on") {
    // 999999970 usable, for one move. With the increment, 9/10 of it is the limit for both.
    CHECK(text(timeBudget(1000000000, 1000000000, 1)) == "soft 899999973, hard 899999973");
    CHECK(text(timeBudget(-1000000000, -1000000000, std::numeric_limits<int>::min())) == "soft 1, hard 1");
}

TEST_CASE("movetime: both limits are the time without the margin, and at least 1") {
    CHECK(text(moveTimeBudget(1000)) == "soft 970, hard 970");
    CHECK(text(moveTimeBudget(32)) == "soft 2, hard 2");
    for (std::int64_t time : {-100, 0, 1, 30, 31}) {
        CAPTURE(time);
        CHECK(text(moveTimeBudget(time)) == "soft 1, hard 1");
    }
}

TEST_SUITE_END();
