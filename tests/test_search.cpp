#include "search.h"

#include "evaluate.h"
#include "random_games.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <limits>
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

static Outcome searchWith(Searcher& searcher, const Position& pos, const Limits& limits,
                          const std::vector<std::uint64_t>& earlierKeys = {}, bool stopFirst = false) {
    Outcome outcome;
    const std::atomic<bool> stop = stopFirst;
    outcome.result = searcher.run(pos, earlierKeys, limits, stop,
                                  [&](const SearchInfo& info) { outcome.infos.push_back(info); });
    return outcome;
}

static Outcome searchTo(Searcher& searcher, int depth, const Position& pos,
                        const std::vector<std::uint64_t>& earlierKeys = {}) {
    Limits limits;
    limits.depth = depth;
    return searchWith(searcher, pos, limits, earlierKeys);
}

static Outcome searchTo(int depth, const Position& pos, const std::vector<std::uint64_t>& earlierKeys = {}) {
    return searchTo(*std::make_unique<Searcher>(), depth, pos, earlierKeys);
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
        {"r1bqkbnr/pppp1ppp/2n5/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R b KQkq - 3 3", 3},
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

TEST_CASE("captures are followed to the end before a position is judged") {
    const Position freeQueen = fromFen("6k1/8/8/3q4/8/8/8/3R2K1 w - - 0 1");
    CHECK(toText(searchTo(1, freeQueen).result.best) == "d1d5");
    CHECK(searchTo(1, freeQueen).result.score > 400);
    const Position defendedPawn = fromFen("6k1/8/4p3/3p4/8/8/8/3Q2K1 w - - 0 1");
    CHECK(toText(searchTo(1, defendedPawn).result.best) != "d1d5");
    CHECK(searchTo(1, defendedPawn).result.score > 600);
}


TEST_CASE("a losing side finds a perpetual check") {
    // h5e8 g8h7 e8h5 h7g8 brings the position back. Otherwise Black mates or stays far ahead.
    const Position pos = fromFen("6k1/6p1/8/7Q/8/8/rr6/7K w - - 0 1");
    const SearchResult result = searchTo(4, pos).result;
    CHECK(toText(result.best) == "h5e8");
    CHECK(result.score == 0);
    CHECK(searchTo(4, swapColors(pos)).result.score == 0);
}

TEST_CASE("a position from before the root must occur twice to make a draw") {
    // Black is a queen down, and only f6g8 goes back to an earlier position.
    Position pos = fromFen("rnb1kbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    std::vector<std::uint64_t> keys;
    auto shuffle = [&](std::initializer_list<Move> moves) {
        for (const Move m : moves) {
            keys.push_back(pos.key());
            pos.play(m);
        }
    };
    const Move g1f3 = makeMove(6, 21), g8f6 = makeMove(62, 45), f3g1 = makeMove(21, 6), f6g8 = makeMove(45, 62);

    shuffle({g1f3, g8f6, f3g1});
    for (int depth = 1; depth <= 2; ++depth) CHECK(searchTo(depth, pos, keys).result.score < -500);
    shuffle({f6g8, g1f3, g8f6, f3g1});
    for (int depth = 1; depth <= 2; ++depth) {
        const SearchResult result = searchTo(depth, pos, keys).result;
        CHECK(toText(result.best) == "f6g8");
        CHECK(result.score == 0);
    }
}


TEST_CASE("a very deep limit never goes past MaxPly") {
    // Locked pawns leave g1 and h1 to the white king and the back rank to the black one, so every line soon repeats.
    const Position pos = fromFen("k7/1p1p1p1p/1P1P1P1P/8/8/p1p1p1p1/P1P1P1P1/5BK1 b - - 0 1");
    for (const int depth : {1000, 0}) {  // 0 is no limit
        CAPTURE(depth);
        const Outcome outcome = searchTo(depth, pos);
        CHECK(outcome.result.depth == MaxPly - 1);
        REQUIRE(outcome.infos.size() == MaxPly - 1);
        CHECK(outcome.infos.back().selDepth > 10);
        for (const SearchInfo& info : outcome.infos) {
            CHECK(info.selDepth <= MaxPly);
            CHECK(info.line.size() <= MaxPly);
        }
    }
}

TEST_CASE("50 moves without progress is a draw, except when it is checkmate") {
    for (int depth = 1; depth <= 2; ++depth) {
        CAPTURE(depth);
        // Every move is quiet, and a1a8 gives a check that is not mate.
        CHECK(searchTo(depth, fromFen("7k/8/8/8/3K4/8/8/R7 w - - 97 90")).result.score > 400);
        CHECK(searchTo(depth, fromFen("7k/8/8/8/3K4/8/8/R7 w - - 99 90")).result.score == 0);
        // a1a8 is mate.
        CHECK(searchTo(depth, fromFen("7k/8/6K1/8/8/8/8/R7 w - - 99 90")).result.score == Mate - 1);
    }
}


TEST_CASE("too little material is a draw") {
    // Black is behind, but d5e4 takes the last pawn.
    const Position pos = fromFen("8/8/8/3k4/4P3/8/8/B3K3 b - - 0 1");
    for (int depth = 1; depth <= 2; ++depth) CHECK(searchTo(depth, pos).result.score == 0);
}

TEST_CASE("a root that is already a draw is still searched") {
    const SearchResult capture = searchTo(1, fromFen("6k1/8/8/3q4/8/8/8/3R2K1 w - - 1000 600")).result;
    CHECK(toText(capture.best) == "d1d5");
    CHECK(capture.score == 500);
    // Every move is quiet, so all of them draw.
    const SearchResult quiet = searchTo(1, fromFen("7k/8/8/8/3K4/8/8/R7 w - - 1000 600")).result;
    CHECK(quiet.best != Move{});
    CHECK(quiet.score == 0);
}

TEST_CASE("a repetition can be 6 half-moves apart") {
    // Both kings walk in a triangle. Black is a rook down, and g7h8 makes the third occurrence.
    Position pos = fromFen("7k/8/8/8/8/3R4/8/K7 w - - 0 1");
    const Move triangle[] = {makeMove(0, 1), makeMove(63, 62), makeMove(1, 9),
                             makeMove(62, 54), makeMove(9, 0), makeMove(54, 63)};
    std::vector<std::uint64_t> keys;
    for (int i = 0; i < 11; ++i) {
        keys.push_back(pos.key());
        pos.play(triangle[i % 6]);
    }
    const SearchResult result = searchTo(1, pos, keys).result;
    CHECK(toText(result.best) == "g7h8");
    CHECK(result.score == 0);
}

TEST_CASE("the position just before the root counts as before the root") {
    // The white king can only step between g1 and h1. So a8b8 h1g1 b8a8 goes back to the position before g1h1.
    // That is only its second occurrence, so Black, a bishop down, does not get a draw.
    Position pos = fromFen("k7/1p1p1p1p/1P1P1P1P/8/8/p1p1p1p1/P1P1P1P1/5BK1 w - - 0 1");
    const std::vector<std::uint64_t> keys = {pos.key()};
    pos.play(makeMove(6, 7));
    CHECK(searchTo(3, pos, keys).result.score == -305);  // bishop 315, king on g1 -20, king on c8 -10
}

TEST_CASE("the best line goes on through quiescence") {
    // The check on g4 is answered at once, and g8f7 is the only move that keeps e6.
    const std::vector<Move> line = searchTo(1, fromFen("6k1/8/4p3/3p4/8/8/8/3Q2K1 w - - 0 1")).infos.back().line;
    REQUIRE(line.size() == 2);
    CHECK(toText(line[0]) == "d1g4");
    CHECK(toText(line[1]) == "g8f7");
}

TEST_CASE("position count and deepest half-move, worked out by hand") {
    // The root, its 4 moves, and e5e4 after e3e4: 6 positions, the last one 2 half-moves deep.
    const Outcome outcome = searchTo(1, fromFen("8/8/8/4k3/8/4P3/8/K7 w - - 0 1"));
    CHECK(outcome.result.nodes == 6);
    CHECK(outcome.infos.back().nodes == 6);
    CHECK(outcome.infos.back().selDepth == 2);
    CHECK(toText(outcome.result.best) == "a1b2");
    CHECK(outcome.result.score == 65);  // pawn 105, king on b2 -10, king on e5 30
}

TEST_CASE("exact position counts in tiny searches") {
    // Each total was checked move by move. If a change is meant to alter them, work out the new ones.
    const struct { std::string fen; std::vector<std::uint64_t> totals; } cases[] = {
        // Kg1 and Kh2 are worth the same, so Kh2 ends as soon as Black's stand-pat score equals beta.
        // g2g1q is not tried.
        {"7k/8/8/8/8/5b2/P5p1/7K w - - 0 1", {3}},
        // Ng6, then Nf7+ with its first answer Kc7, which equals beta and so ends the node, then Ka7.
        {"K2k3N/8/8/3p4/8/8/1r6/8 w - - 0 1", {5}},
        // After Kg1, Bxd7 is worth 245. That raises alpha, so Rxb6 ends at once, and Nxb6 is not tried.
        {"6R1/3N4/1P5r/1b6/8/5k2/7K/8 w - - 0 1", {4}},
        // The count goes on from depth to depth: 3, then 7 more, then 25 more. Kg8 is the best move at depth 2, but at
        // depth 3 it gets no special place after a5a6.
        {"7K/8/7k/P7/8/8/8/8 w - - 0 1", {3, 10, 35}},
        // Kxe2 is the best move at depth 1. In quiescence after d6d7, d7d8q still comes before it.
        {"8/8/3P4/8/8/8/4p1k1/4K3 w - - 0 1", {4, 30}},
    };
    for (const auto& [fen, totals] : cases) {
        CAPTURE(fen);
        const Outcome outcome = searchTo(int(totals.size()), fromFen(fen));
        REQUIRE(outcome.infos.size() == totals.size());
        for (std::size_t i = 0; i < totals.size(); ++i) CHECK(outcome.infos[i].nodes == totals[i]);
    }
}

TEST_CASE("an earlier search leaves nothing behind in the same Searcher") {
    const Position first = fromFen("8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1");
    const Position second = Position::start();
    const auto used = std::make_unique<Searcher>();
    searchTo(*used, 4, first, {second.key(), second.key()});
    const Outcome again = searchTo(*used, 3, second), fresh = searchTo(3, second);
    REQUIRE(again.infos.size() == fresh.infos.size());
    for (std::size_t i = 0; i < fresh.infos.size(); ++i) {
        CAPTURE(i);
        CHECK(again.infos[i].line == fresh.infos[i].line);
        CHECK(again.infos[i].score == fresh.infos[i].score);
        CHECK(again.infos[i].nodes == fresh.infos[i].nodes);
        CHECK(again.infos[i].selDepth == fresh.infos[i].selDepth);
    }
}

// The plain rules of the search, with nothing skipped. Shares no code with it.
struct Minimax {
    std::vector<std::uint64_t> keys;  // of every position in the current line

    int search(const Position& pos, int depth) {
        keys.push_back(pos.key());
        const int score = scoreOf(pos, depth);
        keys.pop_back();
        return score;
    }

private:
    int scoreOf(const Position& pos, int depth) {
        const int ply = int(keys.size()) - 1;
        const bool inCheck = pos.inCheck();
        MoveList legal;
        generateLegal(pos, legal);
        if (legal.size == 0 && inCheck) return -Mate + ply;
        if (ply > 0) {
            if (pos.insufficientMaterial() || pos.halfmove() >= 100) return 0;
            if (std::count(keys.begin(), keys.end(), pos.key()) > 1) return 0;
        }
        if (ply == MaxPly) return evaluate(pos);
        if (depth > 0 && legal.size == 0) return 0;

        const bool quiet = depth <= 0 && !inCheck;
        int best = quiet ? evaluate(pos) : -Infinite;
        for (int i = 0; i < legal.size; ++i) {
            if (quiet && !isNoisy(pos, legal.moves[i])) continue;
            Position next = pos;
            next.play(legal.moves[i]);
            best = std::max(best, -search(next, depth - 1));
        }
        return best;
    }
};

TEST_CASE("the score equals plain minimax") {
    // Picked from 40,000 random positions. At least two of them change score if a window is one point too narrow,
    // a cutoff comes one point too early, or a draw rule is missing, in the main search or in quiescence.
    const char* const fens[] = {
        "1q6/4rK2/6p1/7r/8/4P3/3k4/4r3 w - - 0 1",
        "Kn6/2Q5/2P4k/B7/8/8/8/8 w - - 97 80",
        "8/8/8/7q/2kp4/8/2K1N3/8 w - - 0 1",
        "8/8/3p1R2/1k4pr/6K1/8/2R1Q3/4B3 b - - 0 1",
        "8/2P3K1/8/R6P/1kpB3B/8/8/7R w - - 98 80",
        "k7/2K5/2p5/8/8/8/8/4B3 b - - 97 80",
        "8/P5r1/K7/8/8/8/7k/8 b - - 0 1",
        "3K2k1/1P6/8/8/8/8/2r5/8 b - - 0 1",
        "4Q2k/7q/8/3R4/8/2K5/7p/8 b - - 0 1",
        "Rk6/4P3/8/3p4/4R2R/3K4/1P4P1/R2B4 b - - 0 1",
        "1K3R2/8/8/7k/5P2/8/3Q1Q2/8 w - - 97 80",
        "8/8/8/7K/7P/5Q2/8/5k2 b - - 98 80",
        "8/p1P5/4p3/8/2p5/8/4r3/3K1k2 b - - 0 1",
        "8/7K/8/3N4/k7/8/5q2/8 w - - 0 1",
        "5k2/7R/2P1K3/8/2b2P2/8/q7/6R1 w - - 0 1",
        "8/1K6/5k2/7p/4pQ2/5p2/8/6N1 b - - 0 1",
        "2k5/4Kb2/8/4pp2/8/q7/5qp1/8 w - - 0 1",
        "5k2/7q/4K3/3b4/1p6/8/7p/6r1 w - - 0 1",
        "8/2K5/1pp5/7p/2n4p/q7/8/4k3 b - - 98 80",
        "8/5k2/5p2/2p5/8/r7/5p2/1K6 b - - 0 1",
    };
    static_assert(std::size(fens) == 20);
    for (const char* fen : fens) {
        const Position pos = fromFen(fen);
        for (int depth = 1; depth <= 3; ++depth) {
            CAPTURE(fen);
            CAPTURE(depth);
            CHECK(searchTo(depth, pos).result.score == Minimax{}.search(pos, depth));
        }
    }
}


static bool isLegal(const Position& pos, Move m) {
    MoveList legal;
    generateLegal(pos, legal);
    return std::count(legal.moves, legal.moves + legal.size, m) == 1;
}

TEST_CASE("a position limit is exact, and the result is from the last finished depth") {
    const Position pos = Position::start();
    const auto searcher = std::make_unique<Searcher>();
    const Outcome full = searchTo(*searcher, 4, pos);
    // Around the end of the first two depths, and around the 2,048 positions between looks at the clock.
    const std::uint64_t one = full.infos[0].nodes, two = full.infos[1].nodes;
    for (const std::uint64_t limit : {std::uint64_t{1}, std::uint64_t{2}, one - 1, one, one + 1, two, two + 1,
                                      std::uint64_t{2047}, std::uint64_t{2048}, std::uint64_t{2049}}) {
        CAPTURE(limit);
        REQUIRE(limit < full.result.nodes);
        Limits limits;
        limits.depth = 4;
        limits.nodes = limit;
        const Outcome outcome = searchWith(*searcher, pos, limits);
        CHECK(outcome.result.nodes == limit);
        CHECK(isLegal(pos, outcome.result.best));

        // A depth counts only if it finished before the limit.
        std::size_t finished = 0;
        while (full.infos[finished].nodes < limit) ++finished;
        REQUIRE(outcome.infos.size() == finished);
        CHECK(outcome.result.depth == int(finished));
        if (finished > 0) {
            CHECK(outcome.result.best == full.infos[finished - 1].line[0]);
            CHECK(outcome.result.score == full.infos[finished - 1].score);
        }
    }
}


TEST_CASE("stop set before starting still gives a legal move") {
    const Position pos = Position::start();
    Limits limits;
    limits.depth = 5;
    const Outcome outcome = searchWith(*std::make_unique<Searcher>(), pos, limits, {}, true);
    CHECK(isLegal(pos, outcome.result.best));
    CHECK(outcome.result.nodes == 2048);  // the first time it looks
}

TEST_CASE("stop set during a search ends it within 2,048 positions") {
    const Position pos = Position::start();
    Limits limits;
    limits.depth = 5;
    std::atomic<bool> stop = false;
    std::uint64_t nodesAtStop = 0;
    const SearchResult result = std::make_unique<Searcher>()->run(pos, {}, limits, stop, [&](const SearchInfo& info) {
        if (info.depth != 3) return;
        stop = true;
        nodesAtStop = info.nodes;
    });
    CHECK(result.depth >= 3);
    CHECK(isLegal(pos, result.best));
    CHECK(result.nodes - nodesAtStop <= 2048);
}


TEST_CASE("the same search twice gives the same result") {
    const Position pos = fromFen("r1bqkbnr/pppp1ppp/2n5/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R b KQkq - 3 3");
    Limits byDepth, byNodes;
    byDepth.depth = 3;
    byNodes.nodes = 5000;
    const auto searcher = std::make_unique<Searcher>();
    for (const Limits& limits : {byDepth, byNodes}) {
        const SearchResult first = searchWith(*searcher, pos, limits).result;
        const SearchResult second = searchWith(*searcher, pos, limits).result;
        CHECK(first.nodes == second.nodes);
        CHECK(first.score == second.score);
        CHECK(first.best == second.best);
        CHECK(first.depth == second.depth);
    }
}


// The clock tests pretend that the command arrived long ago, or that a limit is days away.
// So they hold however slow the machine is.
static Limits startedAgo(std::int64_t ms) {
    Limits limits;
    limits.depth = 2;
    limits.start = std::chrono::steady_clock::now() - std::chrono::milliseconds(ms);
    return limits;
}

// Already at depth 1 this takes about 50,000 positions, so the clock is looked at many times.
static const char* const ManyQueens = "4k3/qqqqqqq1/8/8/8/8/QQQQQQQ1/4K3 w - - 0 1";

TEST_CASE("time per move") {
    const auto searcher = std::make_unique<Searcher>();
    Limits over = startedAgo(3'600'000);
    over.moveTimeMs = 1000;
    // The start position finishes depth 1 before the first look, and does not start depth 2.
    CHECK(searchWith(*searcher, Position::start(), over).result.depth == 1);
    // Here the first look comes in the middle of depth 1.
    const Position queens = fromFen(ManyQueens);
    const SearchResult stopped = searchWith(*searcher, queens, over).result;
    CHECK(stopped.depth == 0);
    CHECK(stopped.nodes == 2048);
    CHECK(isLegal(queens, stopped.best));

    Limits left = startedAgo(3'600'000);
    left.moveTimeMs = 1'000'000'000;
    CHECK(searchWith(*searcher, Position::start(), left).result.depth == 2);
}

TEST_CASE("the game clock of the side to move") {
    const auto searcher = std::make_unique<Searcher>();
    // 10^10 ms on the clock: the soft limit is 2.4 * 10^8 ms and the hard limit 10^9.
    const std::int64_t clock = 10'000'000'030;
    const Position queens = fromFen(ManyQueens);
    for (const Color us : {White, Black}) {
        CAPTURE(us);
        const Position start = us == White ? Position::start() : swapColors(Position::start());
        const Position many = us == White ? queens : swapColors(queens);

        Limits pastSoft = startedAgo(600'000'000);
        pastSoft.timeMs[us] = clock;
        CHECK(searchWith(*searcher, start, pastSoft).result.depth == 1);
        CHECK(searchWith(*searcher, many, pastSoft).result.depth == 1);  // not cut off in the middle

        Limits pastHard = startedAgo(2'000'000'000);
        pastHard.timeMs[us] = clock;
        CHECK(searchWith(*searcher, many, pastHard).result.nodes == 2048);

        // Both of these raise the soft limit above the time used.
        Limits withIncrement = pastSoft;
        withIncrement.incMs[us] = 1'000'000'000;
        CHECK(searchWith(*searcher, start, withIncrement).result.depth == 2);
        Limits lastMove = pastSoft;
        lastMove.movesToGo = 1;
        CHECK(searchWith(*searcher, start, lastMove).result.depth == 2);

        Limits theirs = startedAgo(600'000'000);
        theirs.timeMs[opposite(us)] = 1;
        theirs.incMs[opposite(us)] = 1;
        CHECK(searchWith(*searcher, start, theirs).result.depth == 2);

        // Both clocks set, as in a game. Only ours counts, whichever is larger.
        Limits oursSmaller = pastSoft;
        oursSmaller.timeMs[opposite(us)] = 100 * clock;
        oursSmaller.incMs[opposite(us)] = 1'000'000'000;
        CHECK(searchWith(*searcher, start, oursSmaller).result.depth == 1);
        Limits oursLarger = pastSoft;
        oursLarger.timeMs[us] = 100 * clock;
        oursLarger.timeMs[opposite(us)] = clock;
        CHECK(searchWith(*searcher, start, oursLarger).result.depth == 2);
        Limits ourIncrement = withIncrement;
        ourIncrement.timeMs[opposite(us)] = clock;
        CHECK(searchWith(*searcher, start, ourIncrement).result.depth == 2);
    }
}

TEST_CASE("with several limits, the first one reached wins") {
    const auto searcher = std::make_unique<Searcher>();
    const std::int64_t farAway = 1'000'000'000'000;
    Limits limits = startedAgo(3'600'000);
    limits.timeMs[White] = farAway;
    limits.moveTimeMs = 1000;
    CHECK(searchWith(*searcher, Position::start(), limits).result.depth == 1);
    CHECK(searchWith(*searcher, fromFen(ManyQueens), limits).result.nodes == 2048);  // the hard limit too
    limits.timeMs[White] = 1000;
    limits.moveTimeMs = farAway;
    CHECK(searchWith(*searcher, Position::start(), limits).result.depth == 1);
    limits.timeMs[White] = farAway;
    CHECK(searchWith(*searcher, Position::start(), limits).result.depth == 2);
    limits.nodes = 30;
    CHECK(searchWith(*searcher, Position::start(), limits).result.nodes == 30);
}

TEST_CASE("a search that runs on the real clock uses its time, and ends") {
    Limits limits;
    limits.moveTimeMs = 80;
    limits.start = std::chrono::steady_clock::now();
    const Outcome outcome = searchWith(*std::make_unique<Searcher>(), Position::start(), limits);
    CHECK(std::chrono::steady_clock::now() - limits.start >= std::chrono::milliseconds(50));
    CHECK(isLegal(Position::start(), outcome.result.best));
}


TEST_CASE("the largest and smallest limits are safe") {
    const Position pos = Position::start();
    const auto searcher = std::make_unique<Searcher>();
    const std::int64_t most = 1'000'000'000'000'000'000;
    for (const int movesToGo : {std::numeric_limits<int>::min(), 0, 1, std::numeric_limits<int>::max()}) {
        CAPTURE(movesToGo);
        Limits limits = startedAgo(3'600'000);
        limits.timeMs[White] = limits.incMs[White] = most;
        limits.moveTimeMs = most;
        limits.movesToGo = movesToGo;
        limits.nodes = std::numeric_limits<std::uint64_t>::max();
        CHECK(searchWith(*searcher, pos, limits).result.depth == 2);

        // A clock that has run out still leaves time for one depth.
        limits.timeMs[White] = limits.incMs[White] = -most;
        CHECK(searchWith(*searcher, pos, limits).result.depth == 1);
        limits.timeMs[White].reset();
        limits.moveTimeMs = -most;
        CHECK(searchWith(*searcher, pos, limits).result.depth == 1);
    }

    for (const int depth : {std::numeric_limits<int>::min(), -1, 0, std::numeric_limits<int>::max()}) {
        CAPTURE(depth);
        Limits limits;
        limits.depth = depth;
        limits.nodes = 3000;
        CHECK(searchWith(*searcher, pos, limits).result.nodes == 3000);
    }
}

TEST_CASE("move ordering saves work, in the main search and in quiescence") {
    CHECK(searchTo(5, Position::start()).result.nodes < 156'387);  // the count without any ordering
    Limits limits;
    limits.nodes = 50'000;
    // Without ordering in quiescence, depth 1 takes 5.5 million positions here.
    limits.depth = 1;
    const Position captures = fromFen("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1");
    CHECK(searchWith(*std::make_unique<Searcher>(), captures, limits).result.depth == 1);
    // Without ordering below the root in the main search, depth 3 takes 139,000 here.
    limits.depth = 3;
    const Position pins = fromFen("r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10");
    CHECK(searchWith(*std::make_unique<Searcher>(), pins, limits).result.depth == 3);
}

TEST_CASE("the previous best move is tried first at the root") {
    // Depth 1 likes a1a7, the rook on its best rank. At depth 2 every line reaches the 50-move draw, and the first
    // of equal moves is kept. a1a7 is generated long after a1b1.
    const Outcome outcome = searchTo(2, fromFen("7k/8/8/8/3K4/8/8/R7 w - - 98 90"));
    CHECK(toText(outcome.infos[0].line[0]) == "a1a7");
    CHECK(toText(outcome.infos[1].line[0]) == "a1a7");
    CHECK(outcome.infos[1].score == 0);
}

TEST_SUITE_END();
