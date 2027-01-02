#include "nnue.h"

#include "random_games.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>

using namespace cb;

TEST_SUITE_BEGIN("nnue");

static std::unique_ptr<Accumulator> refreshed(const Network& net, const Position& pos) {
    auto acc = std::make_unique<Accumulator>();
    refresh(net, pos, *acc);
    return acc;
}

static int between(SplitMix64& random, int low, int high) {
    return low + int(random.next() % std::uint64_t(high - low + 1));
}

// Every weight is random, within the limits that training keeps to.
static std::unique_ptr<Network> randomNet() {
    SplitMix64 random{1};
    auto net = std::make_unique<Network>();
    for (auto& weights : net->inputWeights)
        for (auto& w : weights) w = std::int16_t(between(random, -505, 505));
    for (auto& w : net->inputBias) w = std::int16_t(between(random, -505, 505));
    for (auto& w : net->outputWeights) w = std::int16_t(between(random, -127, 127));
    net->outputBias = std::int16_t(between(random, -32000, 32000));
    return net;
}

static Position fromFen(const std::string& fen) {
    std::string error;
    return Position::fromFen(fen, error).value();
}

TEST_CASE("input numbers of a few pieces, from both sides") {
    // Each input's weight is its own number, so a total is the sum of the input numbers.
    const auto net = std::make_unique<Network>();
    for (int i = 0; i < 768; ++i) net->inputWeights[i][0] = std::int16_t(i);

    const auto kings = refreshed(*net, fromFen("4k3/8/8/8/8/8/8/4K3 w - - 0 1"));
    CHECK(kings->side[White][0] == (320 + 4) + (384 + 320 + 60));
    CHECK(kings->side[Black][0] == (320 + 4) + (384 + 320 + 60));

    const struct { std::string board; int white, black; } cases[] = {
        {"4k3/8/8/8/8/8/4P3/4K3", 12, 384 + 52},                // white pawn e2
        {"4k3/p7/8/8/8/8/8/4K3", 384 + 48, 8},                  // black pawn a7
        {"4k3/8/8/8/8/8/8/4K1N1", 64 + 6, 384 + 64 + 62},       // white knight g1
        {"4k3/8/8/2b5/8/8/8/4K3", 384 + 128 + 34, 128 + 26},    // black bishop c5
        {"4k3/8/8/8/8/8/8/4K2R", 192 + 7, 384 + 192 + 63},      // white rook h1
        {"q3k3/8/8/8/8/8/8/4K3", 384 + 256 + 56, 256 + 0},      // black queen a8
    };
    for (const auto& [board, white, black] : cases) {
        CAPTURE(board);
        const auto acc = refreshed(*net, fromFen(board + " w - - 0 1"));
        CHECK(acc->side[White][0] - kings->side[White][0] == white);
        CHECK(acc->side[Black][0] - kings->side[Black][0] == black);
    }
}

TEST_CASE("a tiny net gives the result worked out by hand") {
    const auto net = std::make_unique<Network>();
    // White sees the pawn as input 12, its own king as 324 and the other king as 764. Black sees 436, 764 and 324.
    net->inputBias[0] = 10;
    net->inputWeights[324][0] = 50;
    net->inputWeights[764][0] = -30;
    net->inputWeights[12][0] = 100;
    net->inputWeights[436][0] = 200;
    net->inputBias[127] = 7;
    net->inputWeights[12][127] = 300;
    net->inputWeights[436][127] = -300;
    const auto acc = refreshed(*net, fromFen("4k3/8/8/8/8/8/4P3/4K3 w - - 0 1"));
    CHECK(acc->side[White][0] == 130);
    CHECK(acc->side[White][127] == 307);  // counts as 255
    CHECK(acc->side[Black][0] == 230);
    CHECK(acc->side[Black][127] == -293);  // counts as 0

    net->outputWeights[0] = 64;
    net->outputWeights[127] = -32;
    net->outputWeights[128] = -20;
    net->outputWeights[255] = 99;
    net->outputBias = 163;
    // 130*130*64 - 255*255*32 - 230*230*20 = -2057200, / 255 = -8067, + 163 = -7904, * 400 / 16320 = -193.7
    CHECK(evaluate(*net, *acc, White) == -193);
    // 230*230*64 - 130*130*20 + 255*255*99 = 9485075, / 255 = 37196, + 163 = 37359, * 400 / 16320 = 915.7
    CHECK(evaluate(*net, *acc, Black) == 915);
}

TEST_CASE("update equals refresh, after every move of random games and after a pass") {
    const std::unique_ptr<const Network> random = randomNet();
    const auto updated = std::make_unique<Accumulator>();  // still holds the totals of another position at each update
    for (const Network* net : {random.get(), &netData})
        playRandomGames([&](const Position& before, Move m, const Position& after) {
            CAPTURE(before.toFen());
            CAPTURE(toText(m));
            const auto old = refreshed(*net, before), expected = refreshed(*net, after);
            Position passed = before;
            passed.playNull();
            update(*net, before, passed, *old, *updated);
            CHECK(std::memcmp(updated.get(), old.get(), sizeof(Accumulator)) == 0);
            update(*net, before, after, *old, *updated);
            CHECK(std::memcmp(updated.get(), expected.get(), sizeof(Accumulator)) == 0);
        });
}

TEST_CASE("the AVX2 sum equals the plain one") {
    constexpr int ExtremeTotals[] = {-32768, -16665, -256, -1, 0, 1, 254, 255, 256, 16665, 32767};
    SplitMix64 random{1};
    const auto net = std::make_unique<Network>();
    const auto acc = std::make_unique<Accumulator>();
    net->outputBias = 1;  // comes right after the weights, and must not be read as one
    const auto check = [&] {
        for (const Color us : {White, Black}) CHECK(outputSum(*net, *acc, us) == outputSumPlain(*net, *acc, us));
    };
    for (int round = 0; round < 1000; ++round) {
        for (auto& totals : acc->side)
            for (auto& total : totals)
                total = std::int16_t(random.next() % 4 ? between(random, -50, 300)
                                                       : ExtremeTotals[random.next() % std::size(ExtremeTotals)]);
        for (auto& w : net->outputWeights)
            w = std::int16_t(random.next() % 4 ? between(random, -127, 127) : random.next() % 2 ? 127 : -127);
        check();
    }
    for (const int weight : {127, -127}) {
        std::ranges::fill(net->outputWeights, std::int16_t(weight));
        for (const int total : ExtremeTotals) {
            for (auto& totals : acc->side) std::ranges::fill(totals, std::int16_t(total));
            CAPTURE(weight);
            CAPTURE(total);
            check();
            const int v = total < 0 ? 0 : total > 255 ? 255 : total;
            CHECK(outputSum(*net, *acc, White) == v * v * weight * 256);
        }
    }
}

TEST_CASE("evaluate at the largest sums, at its limits, and when it rounds") {
    const auto net = std::make_unique<Network>();
    const auto acc = std::make_unique<Accumulator>();
    for (const int sign : {1, -1}) {
        CAPTURE(sign);
        const auto score = [&](int bias) {
            net->outputBias = std::int16_t(sign * bias);
            return sign * evaluate(*net, *acc, White);
        };
        for (auto& totals : acc->side) std::ranges::fill(totals, std::int16_t(255));
        std::ranges::fill(net->outputWeights, std::int16_t(sign * 127));
        CHECK(score(32767) == MateBound - 1);  // the sum is 2114092800

        // Weights that add up to 4939, so the sum / 255 is 255 * 4939 = 1259445.
        std::ranges::fill(net->outputWeights, std::int16_t(0));
        std::fill_n(net->outputWeights, 38, std::int16_t(sign * 127));
        net->outputWeights[38] = std::int16_t(sign * 113);
        CHECK(score(51) == MateBound - 2);
        CHECK(score(92) == MateBound - 1);
        CHECK(score(133) == MateBound - 1);  // one more without the limit

        // Both divisions round towards zero. One point of the score is 40.8 before the last one.
        for (auto& totals : acc->side) std::ranges::fill(totals, std::int16_t(1));
        std::ranges::fill(net->outputWeights, std::int16_t(0));
        net->outputWeights[0] = net->outputWeights[1] = std::int16_t(sign * 127);
        CHECK(score(40) == 0);     // 254 / 255 adds nothing
        CHECK(score(-41) == -1);  // and takes nothing away
        CHECK(score(81) == 1);
        CHECK(score(82) == 2);
    }
}

TEST_CASE("swapping the colours gives the same score") {
    const std::unique_ptr<const Network> random = randomNet();
    for (const Network* net : {random.get(), &netData})
        playRandomGames([&](const Position&, Move, const Position& pos) {
            CAPTURE(pos.toFen());
            const Position swapped = swapColors(pos);
            CHECK(evaluate(*net, *refreshed(*net, swapped), swapped.sideToMove()) ==
                  evaluate(*net, *refreshed(*net, pos), pos.sideToMove()));
        });
}

// Keep this test for every net. Beyond these limits the maths overflows, and the scores are wrong without any error.
TEST_CASE("the weights of the built-in net are small enough") {
    const auto largest = [](const auto& weights) {
        int most = 0;
        for (const int w : weights) most = std::max(most, std::abs(w));
        return most;
    };
    for (const auto& weights : netData.inputWeights) CHECK(largest(weights) <= 505);
    CHECK(largest(netData.inputBias) <= 505);
    CHECK(largest(netData.outputWeights) <= 127);
}

TEST_CASE("the built-in net gives the scores that the trainer printed") {
    std::ifstream file(REFERENCE_FILE);
    int lines = 0;
    for (std::string line; std::getline(file, line); ++lines) {
        CAPTURE(line);
        const std::size_t bar = line.find(" | ");
        REQUIRE(bar != std::string::npos);
        const Position pos = fromFen(line.substr(0, bar));
        const int expected = std::stoi(line.substr(bar + 3));
        // The trainer uses the exact weights, and we use rounded ones.
        const int score = evaluate(netData, *refreshed(netData, pos), pos.sideToMove());
        CHECK(std::abs(score - expected) <= std::max(40, std::abs(expected) / 20));
    }
    CHECK(lines == 10);
}

TEST_SUITE_END();
