#include "types.h"

#include <doctest/doctest.h>

#include <initializer_list>

using namespace cb;

TEST_SUITE_BEGIN("types");

TEST_CASE("move packing round trip for every field") {
    for (MoveKind kind : {Normal, Promotion, EnPassant, Castling})
        for (PieceType promotion : {Knight, Bishop, Rook, Queen})
            for (Square from = 0; from < 64; ++from)
                for (Square to = 0; to < 64; ++to) {
                    const Move m = makeMove(from, to, kind, promotion);
                    REQUIRE(m.from() == from);
                    REQUIRE(m.to() == to);
                    REQUIRE(m.kind() == kind);
                    REQUIRE(m.promotion() == promotion);
                }

    CHECK(Normal == 0);
    CHECK(Promotion == 1);
    CHECK(EnPassant == 2);
    CHECK(Castling == 3);

    // The bit layout itself: from 0-5, to 6-11, promotion 12-13, kind 14-15.
    CHECK(makeMove(63, 0).raw == 0x003F);
    CHECK(makeMove(0, 63).raw == 0x0FC0);
    CHECK(makeMove(0, 0, Normal, Queen).raw == 0x3000);
    CHECK(makeMove(0, 0, Castling).raw == 0xC000);
}

TEST_CASE("NoSquare is just past h8") {
    CHECK(NoSquare == 64);
}

TEST_CASE("score constants do not overlap") {
    CHECK(Infinite == 32000);
    CHECK(NoScore == 32001);
    CHECK(Mate == 31000);
    CHECK(MaxPly == 128);
    CHECK(MateBound == Mate - MaxPly);
    CHECK(0 < MateBound);
    CHECK(MateBound < Mate);
    CHECK(Mate < Infinite);
    CHECK(Infinite < NoScore);
    CHECK(NoScore <= INT16_MAX);
}

TEST_CASE("toText: a normal move") {
    CHECK(toText(makeMove(12, 28)) == "e2e4");
}

TEST_CASE("toText: a promotion") {
    CHECK(toText(makeMove(52, 60, Promotion, Queen)) == "e7e8q");
    CHECK(toText(makeMove(52, 60, Promotion, Rook)) == "e7e8r");
    CHECK(toText(makeMove(52, 60, Promotion, Bishop)) == "e7e8b");
    CHECK(toText(makeMove(52, 60, Promotion, Knight)) == "e7e8n");
}

TEST_CASE("toText: castling is the king's move") {
    CHECK(toText(makeMove(4, 6, Castling)) == "e1g1");
}

TEST_CASE("toText: en passant") {
    CHECK(toText(makeMove(36, 43, EnPassant)) == "e5d6");
}

TEST_CASE("toText: no move") {
    CHECK(toText(Move{0}) == "0000");
}

// Published outputs of the reference splitmix64.c, checked by the compiler.
constexpr bool splitMixGives(std::uint64_t seed, std::initializer_list<std::uint64_t> expected) {
    SplitMix64 random{seed};
    for (std::uint64_t value : expected)
        if (random.next() != value) return false;
    return true;
}
static_assert(splitMixGives(0, {0xE220A8397B1DCDAF, 0x6E789E6AA1B965F4, 0x06C45D188009454F}));
static_assert(splitMixGives(1234567, {6457827717110365317u, 3203168211198807973u, 9817491932198370423u,
                                      4593380528125082431u, 16408922859458223821u}));

TEST_SUITE_END();
