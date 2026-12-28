#include "search.h"

#include "random_games.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using namespace cb;

TEST_SUITE_BEGIN("search");

static Position fromFen(std::string_view fen) {
    std::string error;
    const auto pos = Position::fromFen(fen, error);
    REQUIRE_MESSAGE(pos.has_value(), fen, ": ", error);
    return *pos;
}

struct Outcome {
    SearchResult result;
    std::vector<SearchInfo> infos;  // one for each finished depth
};

static Outcome searchTo(int depth, const Position& pos) {
    Outcome outcome;
    Limits limits;
    limits.depth = depth;
    const std::atomic<bool> stop = false;
    outcome.result = std::make_unique<Searcher>()->run(
        pos, {}, limits, stop, [&](const SearchInfo& info) { outcome.infos.push_back(info); });
    return outcome;
}

TEST_CASE("mate in 1") {
    const Position pos = fromFen("6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1");
    for (int depth = 2; depth <= 4; ++depth) {
        CAPTURE(depth);
        const SearchResult result = searchTo(depth, pos).result;
        CHECK(toText(result.best) == "d1d8");
        CHECK(result.score == Mate - 1);
        const SearchResult swapped = searchTo(depth, swapColors(pos)).result;
        CHECK(toText(swapped.best) == "d8d1");
        CHECK(swapped.score == Mate - 1);
    }
}

TEST_CASE("mate in 2") {
    const Position pos = fromFen("7k/8/8/8/8/8/R7/1R4K1 w - - 0 1");
    CHECK(searchTo(4, pos).result.score == Mate - 3);
    CHECK(searchTo(4, swapColors(pos)).result.score == Mate - 3);
}


TEST_CASE("being mated gives a negative score with the right distance") {
    const Position pos = fromFen("7k/1R6/8/8/8/8/R7/6K1 b - - 0 1");  // only h8g8, then a2a8 is mate
    for (int depth = 3; depth <= 4; ++depth) {
        CAPTURE(depth);
        CHECK(searchTo(depth, pos).result.score == -(Mate - 2));
        CHECK(searchTo(depth, swapColors(pos)).result.score == -(Mate - 2));
    }
}


TEST_CASE("no legal move at the root") {
    const Outcome mate = searchTo(3, fromFen("7k/6Q1/6K1/8/8/8/8/8 b - - 0 1"));
    CHECK(mate.result.best == Move{});
    CHECK(mate.result.score == -Mate);
    CHECK(mate.infos.empty());

    const Outcome stalemate = searchTo(3, fromFen("7k/5Q2/8/6K1/8/8/8/8 b - - 0 1"));
    CHECK(stalemate.result.best == Move{});
    CHECK(stalemate.result.score == 0);
    CHECK(stalemate.infos.empty());
}


TEST_CASE("stalemate below the root scores 0") {
    // White is far behind, but g5g6 and g5h6 leave Black without a move.
    const Position pos = fromFen("7k/p1p4P/p1p5/p1p3K1/P1P5/8/8/8 w - - 0 1");
    CHECK(searchTo(2, pos).result.score == 0);
}


TEST_CASE("every depth is reported once, with a best line of legal moves") {
    const struct { std::string fen; int depth; } cases[] = {
        {Position::start().toFen(), 4},
        {"r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 3},
        {"8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 4},
        {"7k/8/8/8/8/8/R7/1R4K1 w - - 0 1", 5},
    };
    for (const auto& [fen, depth] : cases) {
        CAPTURE(fen);
        const Outcome outcome = searchTo(depth, fromFen(fen));
        REQUIRE(int(outcome.infos.size()) == depth);
        for (int i = 0; i < depth; ++i) {
            CHECK(outcome.infos[i].depth == i + 1);
            CHECK(!outcome.infos[i].line.empty());
            Position pos = fromFen(fen);
            for (const Move m : outcome.infos[i].line) {
                CAPTURE(toText(m));
                MoveList legal;
                generateLegal(pos, legal);
                REQUIRE(std::count(legal.moves, legal.moves + legal.size, m) == 1);
                pos.play(m);
            }
        }
        const SearchInfo& last = outcome.infos.back();
        CHECK(outcome.result.best == last.line[0]);
        CHECK(outcome.result.score == last.score);
        CHECK(outcome.result.depth == depth);
        CHECK(outcome.result.nodes == last.nodes);
    }
}

TEST_CASE("the best line goes all the way to the mate") {
    Position pos = fromFen("7k/8/8/8/8/8/R7/1R4K1 w - - 0 1");
    const Outcome outcome = searchTo(4, pos);
    REQUIRE(!outcome.infos.empty());
    const std::vector<Move> line = outcome.infos.back().line;
    REQUIRE(line.size() == 3);
    for (const Move m : line) pos.play(m);
    MoveList legal;
    generateLegal(pos, legal);
    CHECK(legal.size == 0);
    CHECK(pos.inCheck());
}

TEST_SUITE_END();
