#include "movegen.h"

#include <doctest/doctest.h>

#include <string>

using namespace cb;

// Reference counts: https://www.chessprogramming.org/Perft_Results
static const char* const Start = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
static const char* const Kiwipete = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1";
static const char* const EnPassantAndPins = "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1";
static const char* const Promotions = "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1";
static const char* const Mixed = "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8";

static std::uint64_t count(const char* fen, int depth) {
    std::string error;
    const auto pos = Position::fromFen(fen, error);
    REQUIRE_MESSAGE(pos.has_value(), fen, ": ", error);
    return perft(*pos, depth);
}

// Small enough to run once for every mutant
TEST_SUITE_BEGIN("movegen");

TEST_CASE("perft at depth 3") {
    CHECK(count(Start, 0) == 1);
    CHECK(count(Start, 3) == 8902);
    CHECK(count(Kiwipete, 3) == 97862);
    CHECK(count(EnPassantAndPins, 3) == 2812);
    CHECK(count(Promotions, 3) == 9467);
    CHECK(count(Mixed, 3) == 62379);
}

TEST_SUITE_END();

TEST_SUITE_BEGIN("perft");

TEST_CASE("full perft counts") {
    CHECK(count(Start, 5) == 4865609);
    CHECK(count(Kiwipete, 4) == 4085603);
    CHECK(count(EnPassantAndPins, 5) == 674624);
    CHECK(count(Promotions, 4) == 422333);
    CHECK(count(Mixed, 4) == 2103487);
}

TEST_SUITE_END();

TEST_SUITE_BEGIN("slow");

TEST_CASE("start position perft 6") { CHECK(count(Start, 6) == 119060324); }

TEST_SUITE_END();
