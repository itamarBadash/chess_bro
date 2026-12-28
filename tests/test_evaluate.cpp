#include "evaluate.h"

#include "random_games.h"

#include <doctest/doctest.h>

#include <string>
#include <string_view>

using namespace cb;

TEST_SUITE_BEGIN("evaluate");

// The score with these pieces on the board and White to move, such as "Ke1 ke8 Nd4".
static int score(std::string_view pieces) {
    std::string board = "11111111/11111111/11111111/11111111/11111111/11111111/11111111/11111111";
    for (std::size_t i = 0; i < pieces.size(); i += 4)
        board[std::size_t(('8' - pieces[i + 2]) * 9 + (pieces[i + 1] - 'a'))] = pieces[i];
    std::string error;
    const auto pos = Position::fromFen(board + " w - - 0 1", error);
    REQUIRE_MESSAGE(pos.has_value(), pieces, ": ", error);
    return evaluate(*pos);
}

TEST_CASE("the start position scores 0") { CHECK(evaluate(Position::start()) == 0); }

TEST_CASE("an extra piece raises its owner's score") {
    for (const std::string piece : {"P", "N", "B", "R", "Q"}) {
        CAPTURE(piece);
        CHECK(score("Ke1 ke8 " + piece + "d4") > score("Ke1 ke8"));
    }
    for (const std::string piece : {"p", "n", "b", "r", "q"}) {
        CAPTURE(piece);
        CHECK(score("Ke1 ke8 " + piece + "d5") < score("Ke1 ke8"));
    }
}

TEST_CASE("swapping the colours gives the same score, over random games") {
    playRandomGames([](const Position&, Move, const Position& pos) {
        CAPTURE(pos.toFen());
        CHECK(evaluate(swapColors(pos)) == evaluate(pos));
    });
}

TEST_CASE("value and square bonus of each piece") {
    // Without queens, a king on e1 or e8 scores 0.
    const struct { std::string piece; int expected; } cases[] = {
        {"Pa2", 100}, {"Pd2", 85},  {"Pe2", 85},  {"Pc2", 100}, {"Pe3", 105}, {"Pc4", 110}, {"Pd4", 125}, {"Pe4", 125},
        {"Pf4", 110}, {"Pd5", 130}, {"Pe5", 130}, {"Pe6", 120}, {"Pa7", 155}, {"Pe7", 155},
        {"Na1", 280}, {"Nb1", 290}, {"Nc3", 330}, {"Nd4", 350}, {"Na8", 290},
        {"Ba1", 305}, {"Bd4", 345}, {"Bh8", 315},
        {"Ra1", 500}, {"Rd1", 505}, {"Rd4", 500}, {"Ra7", 520}, {"Rd7", 520}, {"Ra6", 500},
        {"Qa1", 891}, {"Qh4", 900}, {"Qd4", 909},
    };
    for (const auto& [piece, expected] : cases) {
        CAPTURE(piece);
        CHECK(score("Ke1 ke8 " + piece) == expected);
    }
}

TEST_CASE("the largest legal material difference stays below a mate score") {
    // All eight pawns promoted to queens, against a bare king. Strictly inside the limit, so it was not cut off.
    const int most = score("Kc1 Qd3 Qd2 Qe2 Qe3 Qc2 Qf2 Qf3 Qc4 Qd5 Nb5 Ng4 Ba2 Bf1 Ra7 Rb7 kh8");
    CHECK(most > 9 * 900 + 2 * (500 + 330 + 320));
    CHECK(most < MateBound - 1);
    const int least = score("kc8 qd6 qd7 qe7 qe6 qc7 qf7 qf6 qc5 qd4 nb4 ng5 ba7 bf8 ra2 rb2 Kh1");
    CHECK(least < -(9 * 900 + 2 * (500 + 330 + 320)));
    CHECK(least > -(MateBound - 1));
}

TEST_CASE("the king stays home while the opponent has a queen, and heads for the centre without one") {
    CHECK(score("Kg1 ke8 qa8") > score("Ke4 ke8 qa8"));
    CHECK(score("Kg1 ke8") < score("Ke4 ke8"));
    // Our own queen makes no difference.
    CHECK(score("Kg1 ke8 qa8 Qa1") - score("Ke4 ke8 qa8 Qa1") == score("Kg1 ke8 qa8") - score("Ke4 ke8 qa8"));
    CHECK(score("Kg1 ke8 Qa1") - score("Ke4 ke8 Qa1") == score("Kg1 ke8") - score("Ke4 ke8"));
}

TEST_CASE("square bonus of the king") {
    // e1 is worth 0 with or without an enemy queen.
    const struct { std::string king; int withQueen, withoutQueen; } cases[] = {
        {"Ka1", 0, -30},  {"Kb1", 30, -20}, {"Kc1", 30, -10}, {"Kd1", 0, 0},    {"Kf1", 0, -10}, {"Kg1", 30, -20},
        {"Kh1", 0, -30},  {"Kg2", -20, -10}, {"Ke3", -40, 20}, {"Ke4", -60, 30}, {"Kd5", -60, 30}, {"Kh8", -60, -30},
    };
    for (const auto& [king, withQueen, withoutQueen] : cases) {
        CAPTURE(king);
        CHECK(score(king + " ka8 qa7") - score("Ke1 ka8 qa7") == withQueen);
        CHECK(score(king + " ka8") - score("Ke1 ka8") == withoutQueen);
    }
}

TEST_SUITE_END();
