#include "moveorder.h"

#include "random_games.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <numeric>
#include <string>
#include <string_view>
#include <vector>

using namespace cb;

TEST_SUITE_BEGIN("moveorder");

static Position fromFen(std::string_view fen) {
    std::string error;
    const auto pos = Position::fromFen(fen, error);
    REQUIRE_MESSAGE(pos.has_value(), fen, ": ", error);
    return *pos;
}

static std::string toText(const MoveList& moves) {
    std::string text;
    for (int i = 0; i < moves.size; ++i) text += (i > 0 ? " " : "") + toText(moves.moves[i]);
    return text;
}

// These moves in the order they are picked.
static MoveList pickAll(const Position& pos, MoveList moves, Move first = {}) {
    int scores[256];
    scoreMoves(pos, moves, first, scores);
    for (int i = 0; i < moves.size; ++i) pickMove(moves, scores, i);
    return moves;
}

static MoveList generated(const Position& pos, Gen kind) {
    MoveList moves;
    generate(pos, kind, moves);
    return moves;
}

TEST_CASE("captures: most valuable piece taken first, then least valuable piece taking") {
    const Position pos = fromFen("7k/8/Q7/1n1q1r2/p3P3/K1NB4/8/5R2 w - - 0 1");
    CHECK(toText(pickAll(pos, generated(pos, Gen::Noisy))) ==
          "e4d5 c3d5 e4f5 f1f5 c3b5 d3b5 a6b5 c3a4 a6a4 a3a4");
}


TEST_CASE("a bishop is worth exactly as much as a knight") {
    // Pawn takes knight, knight takes bishop, queen takes knight: only the taking piece decides.
    const Position pos = fromFen("7k/8/8/3n2b1/4P3/5N2/8/K2Q4 w - - 0 1");
    CHECK(toText(pickAll(pos, generated(pos, Gen::Noisy))) == "e4d5 f3g5 d1d5");
}

TEST_CASE("a promotion counts what the new piece gains over the pawn") {
    // Gains: queen 800, rook 400, bishop and knight 200. So b7b8q is worth less than taking a queen.
    const Position pos = fromFen("r7/1P6/7k/3q4/8/8/8/K2Q4 w - - 0 1");
    CHECK(toText(pickAll(pos, generated(pos, Gen::Noisy))) == "b7a8q b7a8r d1d5 b7b8q b7a8b b7a8n");
}

TEST_CASE("en passant counts as taking a pawn") {
    const Position pos = fromFen("7k/8/8/3pP3/1p6/3N4/8/K7 w - d6 0 2");
    CHECK(toText(pickAll(pos, generated(pos, Gen::Noisy))) == "e5d6 d3b4");
}


TEST_CASE("equal moves and quiet moves keep the order they were generated in") {
    // All three rooks can take the knight.
    const Position rooks = fromFen("7k/8/8/8/1R1n1R2/8/8/K2R4 w - - 0 1");
    CHECK(toText(pickAll(rooks, generated(rooks, Gen::Noisy))) == "d1d4 b4d4 f4d4");

    playRandomGames([](const Position&, Move, const Position& pos) {
        CAPTURE(pos.toFen());
        const MoveList moves = generated(pos, Gen::All);
        int scores[256];
        scoreMoves(pos, moves, Move{}, scores);
        std::vector<int> order(std::size_t(moves.size));
        std::iota(order.begin(), order.end(), 0);
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return scores[a] > scores[b]; });
        MoveList expected;
        for (const int i : order) expected.add(moves.moves[i]);
        CHECK(toText(pickAll(pos, moves)) == toText(expected));

        // The list has all noisy moves first, so the quiet ones after them stay where they were.
        const int noisy = generated(pos, Gen::Noisy).size;
        CHECK(std::is_sorted(order.begin() + noisy, order.end()));
    });
}


TEST_CASE("the move to try first comes first, if it is in the list") {
    // b7a8q takes a queen while promoting, which no other capture can beat.
    const Position pos = fromFen("q7/1P6/7k/3q4/8/8/8/K2Q4 w - - 0 1");
    const MoveList moves = generated(pos, Gen::All);
    const std::string usual = toText(pickAll(pos, moves));
    CHECK(usual.starts_with("b7a8q "));
    for (int i = 0; i < moves.size; ++i) {
        const std::string first = toText(moves.moves[i]);
        CAPTURE(first);
        // The rest stay in their usual order.
        std::string expected = usual + ' ';
        expected.erase(expected.find(first + ' '), first.size() + 1);
        expected.pop_back();
        CHECK(toText(pickAll(pos, moves, moves.moves[i])) == first + ' ' + expected);
    }
    CHECK(toText(pickAll(pos, moves, Move{})) == usual);
    CHECK(toText(pickAll(pos, moves, makeMove(8, 16))) == usual);  // a2a3: there is nothing on a2
}

TEST_SUITE_END();
