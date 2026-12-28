#include "attacks.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdlib>
#include <string_view>

using namespace cb;

TEST_SUITE_BEGIN("attacks");

// "a1 c3" -> those two squares.
static Bitboard squares(std::string_view names) {
    Bitboard result = 0;
    for (std::size_t i = 0; i < names.size(); i += 3)
        result |= Bitboard{1} << ((names[i + 1] - '1') * 8 + (names[i] - 'a'));
    return result;
}

constexpr Square A1 = 0, E1 = 4, H2 = 15, A4 = 24, D4 = 27, E4 = 28, E5 = 36, H7 = 55, A8 = 56, H8 = 63;

TEST_CASE("knight, king and pawn in a corner, on an edge and in the centre") {
    CHECK(attacks::knight(A1) == squares("b3 c2"));
    CHECK(attacks::knight(H8) == squares("f7 g6"));
    CHECK(attacks::knight(A4) == squares("b2 c3 c5 b6"));
    CHECK(attacks::knight(D4) == squares("b3 b5 c2 c6 e2 e6 f3 f5"));

    CHECK(attacks::king(A1) == squares("a2 b1 b2"));
    CHECK(attacks::king(H8) == squares("g8 g7 h7"));
    CHECK(attacks::king(E1) == squares("d1 f1 d2 e2 f2"));
    CHECK(attacks::king(D4) == squares("c3 d3 e3 c4 e4 c5 d5 e5"));

    CHECK(attacks::pawn(White, A1) == squares("b2"));
    CHECK(attacks::pawn(White, H2) == squares("g3"));
    CHECK(attacks::pawn(White, E4) == squares("d5 f5"));
    CHECK(attacks::pawn(White, A8) == 0);
    CHECK(attacks::pawn(Black, H8) == squares("g7"));
    CHECK(attacks::pawn(Black, H7) == squares("g6"));
    CHECK(attacks::pawn(Black, E5) == squares("d4 f4"));
    CHECK(attacks::pawn(Black, A1) == 0);
}

// All squares whose distance from `from` passes the test, found by trying all 64.
template <typename Test>
static Bitboard slowLeaper(Square from, Test test) {
    Bitboard result = 0;
    for (Square to = 0; to < 64; ++to)
        if (test(to % 8 - from % 8, to / 8 - from / 8)) result |= Bitboard{1} << to;
    return result;
}

TEST_CASE("knight, king and pawn on all squares against a slow version") {
    for (Square s = 0; s < 64; ++s) {
        CAPTURE(s);
        CHECK(attacks::knight(s) == slowLeaper(s, [](int file, int rank) { return std::abs(file * rank) == 2; }));
        CHECK(attacks::king(s) ==
              slowLeaper(s, [](int file, int rank) { return std::max(std::abs(file), std::abs(rank)) == 1; }));
        CHECK(attacks::pawn(White, s) ==
              slowLeaper(s, [](int file, int rank) { return std::abs(file) == 1 && rank == 1; }));
        CHECK(attacks::pawn(Black, s) ==
              slowLeaper(s, [](int file, int rank) { return std::abs(file) == 1 && rank == -1; }));
    }
}

TEST_CASE("rook and bishop on an empty board, and with blockers") {
    const Bitboard rookD4 = squares("d1 d2 d3 d5 d6 d7 d8 a4 b4 c4 e4 f4 g4 h4");
    const Bitboard bishopD4 = squares("a1 b2 c3 e5 f6 g7 h8 a7 b6 c5 e3 f2 g1");

    // Empty board
    CHECK(attacks::rook(A1, 0) == squares("a2 a3 a4 a5 a6 a7 a8 b1 c1 d1 e1 f1 g1 h1"));
    CHECK(attacks::rook(D4, 0) == rookD4);
    CHECK(attacks::bishop(A1, 0) == squares("b2 c3 d4 e5 f6 g7 h8"));
    CHECK(attacks::bishop(D4, 0) == bishopD4);

    // Blockers next to the piece are attacked, and nothing behind them is.
    CHECK(attacks::rook(A1, squares("a2 b1")) == squares("a2 b1"));
    CHECK(attacks::rook(D4, squares("d3 d5 c4 e4")) == squares("d3 d5 c4 e4"));
    CHECK(attacks::rook(D4, squares("d5")) == squares("d1 d2 d3 d5 a4 b4 c4 e4 f4 g4 h4"));
    CHECK(attacks::bishop(A1, squares("b2")) == squares("b2"));
    CHECK(attacks::bishop(D4, squares("c3 c5 e3 e5")) == squares("c3 c5 e3 e5"));
    CHECK(attacks::bishop(D4, squares("e5")) == squares("a1 b2 c3 e5 a7 b6 c5 e3 f2 g1"));

    // Blockers at the edge, off the piece's lines, or under the piece change nothing.
    CHECK(attacks::rook(D4, squares("d1 d8 a4 h4")) == rookD4);
    CHECK(attacks::rook(D4, squares("c3 e5 d4")) == rookD4);
    CHECK(attacks::bishop(D4, squares("a1 h8 a7 g1")) == bishopD4);
    CHECK(attacks::bishop(D4, squares("d5 e4 d4")) == bishopD4);

    // One square short of the edge
    CHECK(attacks::rook(A1, squares("a7 g1")) == squares("a2 a3 a4 a5 a6 a7 b1 c1 d1 e1 f1 g1"));
    CHECK(attacks::bishop(A1, squares("g7")) == squares("b2 c3 d4 e5 f6 g7"));
}

// A square is attacked if it shares a line with `from` and every square between the two is empty.
static Bitboard slowSlider(Square from, Bitboard occupied, bool straight, bool diagonal) {
    Bitboard result = 0;
    for (Square to = 0; to < 64; ++to) {
        const int file = to % 8 - from % 8, rank = to / 8 - from / 8;
        const bool onLine = (straight && (file == 0 || rank == 0)) || (diagonal && std::abs(file) == std::abs(rank));
        if (to == from || !onLine) continue;
        const int distance = std::max(std::abs(file), std::abs(rank));
        const int step = (to - from) / distance;
        bool clear = true;
        for (int i = 1; i < distance; ++i) clear = clear && !(occupied >> (from + i * step) & 1);
        if (clear) result |= Bitboard{1} << to;
    }
    return result;
}

TEST_CASE("rook, bishop and queen on random boards against a slow version") {
    SplitMix64 random{1};
    for (Square s = 0; s < 64; ++s)
        for (int i = 0; i < 1000; ++i) {
            // Half the boards are about half full, the others a quarter full, so that long lines occur too.
            Bitboard occupied = random.next();
            if (i % 2) occupied &= random.next();
            CAPTURE(s);
            CAPTURE(occupied);
            REQUIRE(attacks::rook(s, occupied) == slowSlider(s, occupied, true, false));
            REQUIRE(attacks::bishop(s, occupied) == slowSlider(s, occupied, false, true));
            REQUIRE(attacks::queen(s, occupied) == slowSlider(s, occupied, true, true));
        }
}

TEST_SUITE_END();
