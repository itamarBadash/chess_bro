#include "search.h"

#include "random_games.h"
#include "shortcuts.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace cb;

TEST_SUITE_BEGIN("search");

// Most tests use this net, so that they hold whatever net is built in. It adds up what each piece is worth on its
// square, in centipawns. 64 pairs of totals share that sum x, as 153 + x and 153 - x. Their squares differ by 612 x,
// which with a weight of 17 is exactly 1 centipawn for each x. This works up to about 6000.
static const Network& simpleNet() {
    static const std::unique_ptr<const Network> made = [] {
        auto net = std::make_unique<Network>();
        for (int i = 0; i < 128; ++i) {
            net->inputBias[i] = 153;
            net->outputWeights[i] = i % 2 ? -17 : 17;  // of the side to move. The other side's totals do not count
        }
        for (int t = Pawn; t <= King; ++t)
            for (Square s = 0; s < 64; ++s) {
                const int f = fileOf(s), r = rankOf(s);
                const int centre = 4 - (std::abs(2 * f - 7) + std::abs(2 * r - 7)) / 2;  // -3 to 3
                const bool onDOrE = f == 3 || f == 4;
                const int worth[] = {
                    95 + 5 * r + (r == 6 ? 30 : !onDOrE ? 0 : r == 1 ? -15 : r == 3 || r == 4 ? 15 : 0),
                    320 + 10 * centre - (r == 0 ? 10 : 0),
                    330 + 5 * centre - (r == 0 ? 10 : 0),
                    500 + (r == 6 ? 20 : r == 0 && onDOrE ? 5 : 0),
                    900 + 3 * centre,
                    10 * centre,
                };
                for (int i = 0; i < 128; ++i) {
                    // Spread evenly: the 64 shares differ by 1 at most, and add up to the whole.
                    const int share = (worth[t] + 64 + (i / 2 + s) % 64) / 64 - 1;
                    net->inputWeights[64 * t + s][i] = std::int16_t(i % 2 ? -share : share);
                    net->inputWeights[384 + 64 * t + (s ^ 56)][i] = std::int16_t(i % 2 ? share : -share);
                }
            }
        return net;
    }();
    return *made;
}

static int evaluate(const Position& pos, const Network& net = simpleNet()) {
    const auto acc = std::make_unique<Accumulator>();
    refresh(net, pos, *acc);
    return evaluate(net, *acc, pos.sideToMove());
}

// Some tests look at what a Searcher remembers.
struct cb::Inside {
    static const Network*& net(Searcher& s) { return s.net; }
    static Frame& frame(Searcher& s, int ply) { return s.frames[ply]; }
    static std::uint64_t key(const Searcher& s, int ply) { return s.keys[std::size_t(s.rootIndex + ply)]; }
    static ContinuationHistory& continuation(Searcher& s) { return s.continuation; }
    static void recordCutoff(Searcher& s, const Position& pos, const MoveList& quiets, int depth, int ply) {
        s.recordCutoff(pos, quiets, depth, ply);
    }
    static const FollowUps* followUps(Searcher& s, int ply, int back) { return s.followUps(ply, back); }
    static std::uint64_t nodes(const Searcher& s) { return s.nodes; }
    // As if a search had just started, so that search() can be called for any node.
    static void prepare(Searcher& s, int rootDepth,
                        std::uint64_t nodeLimit = std::numeric_limits<std::uint64_t>::max()) {
        static const std::atomic<bool> stop = false;
        s.keys.assign(MaxPly + 1, 0);
        s.rootIndex = s.selDepth = 0;
        s.nodes = 0;
        s.nodeLimit = nodeLimit;
        s.rootDepth = rootDepth;
        s.hardMs = std::numeric_limits<std::int64_t>::max();
        s.start = std::chrono::steady_clock::now();
        s.stopRequest = &stop;
        s.stopped = false;
        for (Frame& frame : s.frames) {
            frame.current = frame.killers[0] = frame.killers[1] = Move{};
            frame.staticEval = NoScore;
        }
    }
    static int search(Searcher& s, const Position& pos, int depth, int alpha, int beta, int ply, Move without = {}) {
        refresh(*s.net, pos, s.accumulators[ply]);
        return s.search(pos, depth, alpha, beta, ply, without);
    }
};

static Position fromFen(std::string_view fen) {
    std::string error;
    const auto pos = Position::fromFen(fen, error);
    REQUIRE_MESSAGE(pos.has_value(), fen, ": ", error);
    return *pos;
}

// A Searcher with its own Table. Most tests are about the plain search, so they turn everything else off.
constexpr Features Plain{false, false, false}, OnlyTable{true, false, false}, OnlyZeroWindow{false, true, false},
    TableAndZeroWindow{true, true, false}, OnlyShortcuts{true, false, true};  // shortcuts, and Table to see them
struct Engine {
    Table table{1};
    Searcher searcher;
    explicit Engine(Features features = Plain, const Network& net = simpleNet()) : searcher(table, features) {
        Inside::net(searcher) = &net;
    }
};

struct Outcome {
    SearchResult result;
    std::vector<SearchInfo> infos;  // one for each finished depth
};

static Outcome searchWith(Engine& engine, const Position& pos, const Limits& limits,
                          const std::vector<std::uint64_t>& earlierKeys = {}, bool stopFirst = false) {
    Outcome outcome;
    const std::atomic<bool> stop = stopFirst;
    outcome.result = engine.searcher.run(pos, earlierKeys, limits, stop,
                                         [&](const SearchInfo& info) { outcome.infos.push_back(info); });
    return outcome;
}

static Outcome searchTo(Engine& engine, int depth, const Position& pos,
                        const std::vector<std::uint64_t>& earlierKeys = {}) {
    Limits limits;
    limits.depth = depth;
    return searchWith(engine, pos, limits, earlierKeys);
}

static Outcome searchTo(int depth, const Position& pos, const std::vector<std::uint64_t>& earlierKeys = {}) {
    return searchTo(*std::make_unique<Engine>(), depth, pos, earlierKeys);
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
    for (const Features features : {Plain, Features{}})
        for (const auto& [fen, depth] : cases) {
            CAPTURE(fen);
            const Outcome outcome = searchTo(*std::make_unique<Engine>(features), depth, fromFen(fen));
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
    // The check on g4 wins the knight with another check. Then from f8, the king can get to the better square e7.
    std::string line;
    const Outcome outcome = searchTo(1, fromFen("2n3k1/8/8/8/8/8/3P4/3Q2K1 w - - 0 1"));
    for (const Move m : outcome.infos.back().line) line += toText(m) + " ";
    CHECK(line == "d1g4 g8f8 g4c8 f8e7 ");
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
        // The count goes on from depth to depth: 3, then 7 more, then 24 more. Kg8 is the best move at depth 2, but at
        // depth 3 it gets no special place after a5a6. After Kg8 Kh5, a5a6 fails and Kf7 ends the node. So after
        // Kg8 Kg6, history puts a5a6 last, and Kf8 ends the node at once.
        {"7K/8/7k/P7/8/8/8/8 w - - 0 1", {3, 10, 34}},
        // Kxe2 is the best move at depth 1. In quiescence after d6d7, d7d8q still comes before it. After Kd2, e2e1q
        // comes after the quiet e2e1r, because Kxe1 wins the queen. After either, White has only a pawn, less than after d6d7.
        {"8/8/3P4/8/8/8/4p1k1/4K3 w - - 0 1", {4, 28}},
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
    const auto used = std::make_unique<Engine>();
    searchTo(*used, 4, first, {second.key(), second.key()});
    used->searcher.newGame();  // forgets which quiet moves did well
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

TEST_CASE("a Searcher uses the built-in net unless a test changes that") {
    Table table(1);
    CHECK(Inside::net(*std::make_unique<Searcher>(table)) == &netData);
}

// The plain rules of the search, with nothing skipped. Shares no code with it.
struct Minimax {
    const Network& net;
    std::vector<std::uint64_t> keys{};  // of every position in the current line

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
        if (ply == MaxPly) return evaluate(pos, net);
        if (depth > 0 && legal.size == 0) return 0;

        const bool quiet = depth <= 0 && !inCheck;
        int best = quiet ? evaluate(pos, net) : -Infinite;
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
    for (const Network* net : {&simpleNet(), &netData})
        for (const char* fen : fens) {
            const Position pos = fromFen(fen);
            for (int depth = 1; depth <= 3; ++depth) {
                CAPTURE(net == &netData);
                CAPTURE(fen);
                CAPTURE(depth);
                CHECK(searchTo(*std::make_unique<Engine>(Plain, *net), depth, pos).result.score ==
                      Minimax{*net}.search(pos, depth));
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
    for (const Features features : {Plain, OnlyZeroWindow}) {
        const auto searcher = std::make_unique<Engine>(features);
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
            searcher->searcher.newGame();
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
}


TEST_CASE("stop set before starting still gives a legal move") {
    const Position pos = Position::start();
    Limits limits;
    limits.depth = 5;
    const Outcome outcome = searchWith(*std::make_unique<Engine>(), pos, limits, {}, true);
    CHECK(isLegal(pos, outcome.result.best));
    CHECK(outcome.result.nodes == 2048);  // the first time it looks
}

TEST_CASE("stop set during a search ends it within 2,048 positions") {
    const Position pos = Position::start();
    Limits limits;
    limits.depth = 5;
    std::atomic<bool> stop = false;
    std::uint64_t nodesAtStop = 0;
    const auto engine = std::make_unique<Engine>();
    const SearchResult result = engine->searcher.run(pos, {}, limits, stop, [&](const SearchInfo& info) {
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
    const auto searcher = std::make_unique<Engine>();
    for (const Limits& limits : {byDepth, byNodes}) {
        searcher->searcher.newGame();
        const SearchResult first = searchWith(*searcher, pos, limits).result;
        searcher->searcher.newGame();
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
    const auto searcher = std::make_unique<Engine>();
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
    const auto searcher = std::make_unique<Engine>();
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
    const auto searcher = std::make_unique<Engine>();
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
    const Outcome outcome = searchWith(*std::make_unique<Engine>(), Position::start(), limits);
    CHECK(std::chrono::steady_clock::now() - limits.start >= std::chrono::milliseconds(50));
    CHECK(isLegal(Position::start(), outcome.result.best));
}


TEST_CASE("the largest and smallest limits are safe") {
    const Position pos = Position::start();
    const auto searcher = std::make_unique<Engine>();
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
    CHECK(searchWith(*std::make_unique<Engine>(), captures, limits).result.depth == 1);
    // Without ordering below the root in the main search, depth 3 takes 139,000 here.
    limits.depth = 3;
    const Position pins = fromFen("r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10");
    CHECK(searchWith(*std::make_unique<Engine>(), pins, limits).result.depth == 3);
}

TEST_CASE("the previous best move is tried first at the root") {
    // Depth 1 likes a1a7, the rook on its best rank. At depth 2 every line reaches the 50-move draw, and the first
    // of equal moves is kept. a1a7 is generated long after a1b1.
    const Outcome outcome = searchTo(2, fromFen("7k/8/8/8/3K4/8/8/R7 w - - 98 90"));
    CHECK(toText(outcome.infos[0].line[0]) == "a1a7");
    CHECK(toText(outcome.infos[1].line[0]) == "a1a7");
    CHECK(outcome.infos[1].score == 0);
}

TEST_CASE("zero-window search finds the same score, move and line as plain alpha-beta") {
    std::vector<Position> positions;
    int count = 0;
    playRandomGames([&](const Position&, Move, const Position& pos) {
        if (++count % 100 == 0) positions.push_back(pos);
    });
    REQUIRE(positions.size() > 50);
    std::uint64_t plainNodes = 0, nodes = 0;
    for (const Position& pos : positions) {
        CAPTURE(pos.toFen());
        const Outcome plain = searchTo(3, pos);
        const Outcome zeroWindow = searchTo(*std::make_unique<Engine>(OnlyZeroWindow), 3, pos);
        REQUIRE(zeroWindow.infos.size() == plain.infos.size());
        for (std::size_t i = 0; i < plain.infos.size(); ++i) {
            CHECK(zeroWindow.infos[i].score == plain.infos[i].score);
            CHECK(zeroWindow.infos[i].line == plain.infos[i].line);
        }
        plainNodes += plain.result.nodes;
        nodes += zeroWindow.result.nodes;
    }
    CHECK(nodes < plainNodes);
}

TEST_CASE("exact position counts with zero-window search") {
    const struct { std::string fen; std::vector<std::uint64_t> totals; } cases[] = {
        // The only legal move is not the first one tried, and still gets the full window at once.
        {"7k/1R6/8/8/8/8/R7/6K1 b - - 0 1", {2}},
        // e3e4 with its answer, a1b1 twice as it is better, a1a2 once as it is equal, a1b2 twice.
        {"8/8/8/4k3/8/4P3/8/K7 w - - 0 1", {8}},
        // At depth 1, h8g8 is searched twice. Depth 2 takes 7 more: the root, h8g8 and its 3 answers, a5a6 and the
        // answer that refutes it. Depth 3 takes more if a move that is better than beta is searched twice.
        {"7K/8/7k/P7/8/8/8/8 w - - 0 1", {4, 11, 43}},
    };
    for (const auto& [fen, totals] : cases) {
        CAPTURE(fen);
        const Outcome outcome = searchTo(*std::make_unique<Engine>(OnlyZeroWindow), int(totals.size()), fromFen(fen));
        REQUIRE(outcome.infos.size() == totals.size());
        for (std::size_t i = 0; i < totals.size(); ++i) CHECK(outcome.infos[i].nodes == totals[i]);
    }
}

TEST_CASE("zero-window search and Table together save more than each alone") {
    // Table can only end a node if the window is exactly one point wide. With two points, "both" would be 49,813.
    const Position pos = fromFen("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1");
    auto nodes = [&](Features features) {
        return searchTo(*std::make_unique<Engine>(features), 4, pos).result.nodes;
    };
    const std::uint64_t table = nodes(OnlyTable), zeroWindow = nodes(OnlyZeroWindow), both = nodes(TableAndZeroWindow);
    CHECK(both * 3 < table * 2);
    CHECK(both * 3 < zeroWindow * 2);
}

// The rest is about Table.

static Position after(Position pos, std::initializer_list<Move> moves) {
    for (const Move m : moves) REQUIRE(pos.play(m));
    return pos;
}

static std::string text(const std::optional<TableHit>& hit) {
    if (!hit) return "miss";
    constexpr const char* Bounds[] = {"none", "at most", "at least", "exactly"};
    return toText(hit->move) + ", " + Bounds[int(hit->bound)] + " " + std::to_string(hit->score) + ", eval " +
           std::to_string(hit->eval) + ", depth " + std::to_string(hit->depth);
}

static int staticEval(const Position& pos) { return pos.inCheck() ? NoScore : evaluate(pos); }

// Puts a move into Table, in an entry whose score is never used: it is "at most" something very high.
static void plantMove(Table& table, const Position& pos, Move m) {
    table.store(pos.key(), 0, m, MateBound - 1, staticEval(pos), 0, Bound::Upper);
}

TEST_CASE("the same mates are found with Table, also when it still holds an earlier search") {
    const struct { const char* fen; int score; } cases[] = {
        {"6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1", Mate - 1},
        {"7k/8/8/8/8/8/R7/1R4K1 w - - 0 1", Mate - 3},
        {"7k/1R6/8/8/8/8/R7/6K1 b - - 0 1", -(Mate - 2)},
    };
    for (const Features features : {OnlyTable, Features{}}) {
        const auto engine = std::make_unique<Engine>(features);
        for (int round = 0; round < 2; ++round)
            for (const auto& [fen, score] : cases)
                for (int depth = 4; depth <= 5; ++depth) {
                    CAPTURE(fen);
                    CAPTURE(depth);
                    CHECK(searchTo(*engine, depth, fromFen(fen)).result.score == score);
                    CHECK(searchTo(*engine, depth, swapColors(fromFen(fen))).result.score == score);
                }
    }
}

TEST_CASE("with Table, a cleared one gives exactly the same search again") {
    const Position pos = fromFen("r1bqkbnr/pppp1ppp/2n5/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R b KQkq - 3 3");
    const auto engine = std::make_unique<Engine>(OnlyTable);
    const SearchResult first = searchTo(*engine, 5, pos).result;
    engine->table.clear();
    engine->searcher.newGame();
    const SearchResult second = searchTo(*engine, 5, pos).result;
    CHECK(first.nodes == second.nodes);
    CHECK(first.score == second.score);
    CHECK(first.best == second.best);
    CHECK(first.nodes < searchTo(5, pos).result.nodes);  // it saves work, compared to no Table
}

TEST_CASE("each finished depth reports how full Table is") {
    const auto engine = std::make_unique<Engine>(OnlyTable);
    Limits limits;
    limits.depth = 4;
    const std::atomic<bool> stop = false;
    int last = 0;
    engine->searcher.run(Position::start(), {}, limits, stop, [&](const SearchInfo& info) {
        last = info.hashFull;
        CHECK(last == engine->table.hashFull());
    });
    CHECK(last > 0);
}

TEST_CASE("with Table off, nothing is read from it or stored in it") {
    const Position pos = fromFen("7k/8/8/8/3K4/8/8/R7 w - - 0 1");
    const auto engine = std::make_unique<Engine>();
    const SearchResult plain = searchTo(*engine, 3, pos).result;
    CHECK(engine->table.hashFull() == 0);
    CHECK(text(engine->table.probe(pos.key(), 0)) == "miss");
    for (const Move m : {makeMove(0, 1), makeMove(27, 28)})
        engine->table.store(after(pos, {m}).key(), 0, Move{}, -900, -900, 100, Bound::Exact);
    const SearchResult again = searchTo(*engine, 3, pos).result;
    CHECK(again.score == plain.score);
    CHECK(again.nodes == plain.nodes);
}

// White can only go to e1 or c1, and Black to g8, h7 or g7. No capture or check is near.
constexpr Move D1e1 = makeMove(3, 4), D1c1 = makeMove(3, 2), E1f1 = makeMove(4, 5), C1b1 = makeMove(2, 1);
constexpr Move H8g8 = makeMove(63, 62), H8h7 = makeMove(63, 55), H8g7 = makeMove(63, 54);

struct Narrow {
    Position root = Position::start(), node = root;  // node: after d1c1 h8h7
    std::unique_ptr<Engine> engine = std::make_unique<Engine>(OnlyTable);
    Outcome outcome;
};

// Before the last depth, 2 or 3, planted evaluations settle what every line is worth to White: 50 after d1e1, `others`
// after d1c1 with g8 or g7, and `real` after d1c1 h8h7. That last node is searched when the first two are known, so its
// window goes from 50 to `others`, normally one point. Then `plant` can put something there.
static Narrow searchNarrow(int depth, int real, const std::function<void(Table&, const Position&)>& plant = {},
                           int halfmove = 0, int others = 51, Features features = OnlyTable) {
    Narrow n;
    n.engine = std::make_unique<Engine>(features);
    n.root = fromFen("7k/8/8/8/8/p1p1p1p1/P1P1P1P1/3K4 w - - " + std::to_string(halfmove) + " 90");
    n.node = after(n.root, {D1c1, H8h7});
    Table& table = n.engine->table;
    // An entry that says nothing but the evaluation
    auto plantEval = [&](const Position& pos, int forWhite) {
        const int eval = pos.sideToMove() == White ? forWhite : -forWhite;
        table.store(pos.key(), 0, Move{}, MateBound - 1, eval, 0, Bound::Upper);
    };
    Limits limits;
    limits.depth = depth;
    const std::atomic<bool> stop = false;
    n.outcome.result = n.engine->searcher.run(n.root, {}, limits, stop, [&](const SearchInfo& info) {
        n.outcome.infos.push_back(info);
        if (info.depth != depth - 1) return;
        REQUIRE(info.line[0] == D1e1);  // so that it comes first in the last depth too
        for (const Move ours : {D1e1, D1c1})
            for (const Move theirs : {H8g8, H8h7, H8g7}) {
                const int value = ours == D1e1 ? 50 : theirs == H8h7 ? real : others;
                const Position pos = after(n.root, {ours, theirs});
                if (depth == 2) {
                    plantEval(pos, value);
                } else {
                    plantEval(after(pos, {ours == D1e1 ? E1f1 : C1b1}), value);
                    plantEval(after(pos, {makeMove(ours.to(), ours.from())}), -900);
                }
            }
        plantMove(table, after(n.root, {D1c1}), H8g8);  // so that h8h7 does not come first
        if (plant) plant(table, n.node);
    });
    return n;
}

static std::string bestOf(const Narrow& n) {
    return toText(n.outcome.result.best) + " " + std::to_string(n.outcome.result.score);
}

TEST_CASE("the static evaluation in Table is used") {
    for (const int depth : {2, 3}) {
        CAPTURE(depth);
        CHECK(bestOf(searchNarrow(depth, 51)) == "d1c1 51");
        CHECK(bestOf(searchNarrow(depth, -500)) == "d1e1 50");
    }
}

TEST_CASE("a hit ends a node if the window is one point wide, its depth is enough and its bound fits") {
    // With `real` at -500, d1c1 is best only if the hit is used. With 51 it is best unless the hit is used.
    struct Case {
        int real, score;
        Bound bound;
        std::string expected;
    };
    for (const auto& [real, score, bound, expected] : {
             Case{-500, 51, Bound::Lower, "d1c1 51"}, Case{-500, 51, Bound::Exact, "d1c1 51"},
             Case{-500, 51, Bound::Upper, "d1e1 50"}, Case{-500, 700, Bound::Lower, "d1c1 51"},
             Case{51, 50, Bound::Upper, "d1e1 50"}, Case{51, 50, Bound::Exact, "d1e1 50"},
             Case{51, 50, Bound::Lower, "d1c1 51"}, Case{51, -700, Bound::Upper, "d1e1 50"},
         })
        for (const int nodeDepth : {0, 1})
            for (const int hitDepth : {0, 1, 2}) {
                CAPTURE(real);
                CAPTURE(score);
                CAPTURE(bound);
                CAPTURE(nodeDepth);
                CAPTURE(hitDepth);
                const Narrow n = searchNarrow(2 + nodeDepth, real, [&](Table& table, const Position& node) {
                    table.store(node.key(), 2, Move{}, score, real, hitDepth, bound);
                });
                CHECK(bestOf(n) == (hitDepth >= nodeDepth ? expected : real == 51 ? "d1c1 51" : "d1e1 50"));
            }
}

TEST_CASE("a hit does not end a node close to the 50-move limit") {
    for (const int depth : {2, 3}) {
        CAPTURE(depth);
        const auto plant = [](Table& table, const Position& node) {
            table.store(node.key(), 2, Move{}, 51, -500, 50, Bound::Exact);
        };
        CHECK(bestOf(searchNarrow(depth, -500, plant, 87)) == "d1c1 51");  // 89 at the node
        CHECK(bestOf(searchNarrow(depth, -500, plant, 88)) == "d1e1 50");
    }
}

TEST_CASE("a hit never ends a node on the main line, or the root") {
    for (const int depth : {2, 3}) {
        CAPTURE(depth);
        const Narrow n = searchNarrow(depth, -500, [&](Table& table, const Position&) {
            const Position root = fromFen("7k/8/8/8/8/p1p1p1p1/P1P1P1P1/3K4 w - - 0 90");
            table.store(root.key(), 0, D1c1, 400, 0, 100, Bound::Exact);
            table.store(after(root, {D1e1}).key(), 1, Move{}, 400, 0, 100, Bound::Exact);
            table.store(after(root, {D1e1, H8g8}).key(), 2, Move{}, 400, 50, 100, Bound::Exact);
        });
        CHECK(bestOf(n) == "d1e1 50");
        CHECK(int(n.outcome.infos.back().line.size()) == depth);
    }
}

TEST_CASE("a hit does not end a node if the window is two points wide") {
    for (const int depth : {2, 3}) {
        const auto plant = [](Table& table, const Position& node) {
            table.store(node.key(), 2, Move{}, 52, -500, 50, Bound::Exact);
        };
        CHECK(bestOf(searchNarrow(depth, -500, plant, 0, 52)) == "d1e1 50");
    }
}

TEST_CASE("mate scores from Table count from the root") {
    // Stored 5 half-moves from the root as mated in 9, so in 4 from there. In this search the node is at 2.
    const Narrow n = searchNarrow(2, 51, [](Table& table, const Position& node) {
        table.store(node.key(), 5, Move{}, -(Mate - 9), 51, 0, Bound::Exact);
    });
    CHECK(bestOf(n) == "d1e1 50");
    const auto parent = n.engine->table.probe(after(n.root, {D1c1}).key(), 1);
    REQUIRE(parent.has_value());
    CHECK(parent->score == Mate - 6);
}

TEST_CASE("what each kind of node stores") {
    const Narrow n = searchNarrow(3, -500);
    auto entry = [&](std::initializer_list<Move> line) {
        return text(n.engine->table.probe(after(n.root, line).key(), int(line.size())));
    };
    auto eval = [&](std::initializer_list<Move> line) { return std::to_string(evaluate(after(n.root, line))); };
    CHECK(entry({}) == "d1e1, exactly 50, eval " + eval({}) + ", depth 3");
    CHECK(entry({D1c1}) == "h8h7, at least 500, eval " + eval({D1c1}) + ", depth 2");
    CHECK(entry({D1c1, H8g8}) == "c1b1, exactly 51, eval " + eval({D1c1, H8g8}) + ", depth 1");
    CHECK(entry({D1c1, H8h7}) == "0000, at most -500, eval " + eval({D1c1, H8h7}) + ", depth 1");
    // Quiescence
    CHECK(entry({D1c1, H8g8, C1b1}) == "0000, exactly -51, eval -51, depth 0");
    CHECK(entry({D1c1, H8h7, C1b1}) == "0000, at least 500, eval 500, depth 0");

    // A score right at the end of the window, which is from 50 to 51
    for (const int depth : {2, 3}) {
        CAPTURE(depth);
        for (const auto& [real, expected] : {std::pair{50, "0000, at most 50"}, std::pair{51, ", at least 51"}}) {
            const Narrow edge = searchNarrow(depth, real);
            CHECK(text(edge.engine->table.probe(edge.node.key(), 2)).find(expected) != std::string::npos);
        }
    }
}

TEST_CASE("in quiescence, a capture that gets exactly the score we already had is not stored") {
    // h8d8 d5c4 d8c8 already wins the bishop. h8h5 c8f5 h5f5 comes to the same score.
    const Position pos = fromFen("2b4R/8/8/3k4/8/8/8/7K w - - 1 12");
    const auto engine = std::make_unique<Engine>(OnlyTable);
    searchTo(*engine, 1, pos);
    const Position node = after(pos, {makeMove(63, 39), makeMove(58, 37)});
    CHECK(text(engine->table.probe(node.key(), 2)).starts_with("0000, at most 440, "));
}

TEST_CASE("a static evaluation from Table is stored again") {
    const Narrow n = searchNarrow(3, 51, [](Table& table, const Position& node) {
        table.store(node.key(), 2, Move{}, MateBound - 1, 77, 0, Bound::Upper);
    });
    CHECK(n.engine->table.probe(n.node.key(), 2)->depth == 1);
    CHECK(n.engine->table.probe(n.node.key(), 2)->eval == 77);
}

TEST_CASE("nodes in check, checkmate and stalemate are stored too") {
    const Position mate = fromFen("6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1");
    const Position stalemate = fromFen("7k/p1p4P/p1p5/p1p3K1/P1P5/8/8/8 w - - 0 1");
    for (const int depth : {1, 2}) {  // the mate is found in quiescence, then in the main search
        const auto engine = std::make_unique<Engine>(OnlyTable);
        searchTo(*engine, depth, mate);
        const std::string rest = ", eval " + std::to_string(NoScore) + ", depth " + std::to_string(depth - 1);
        CHECK(text(engine->table.probe(after(mate, {makeMove(3, 59)}).key(), 1)) ==
              "0000, exactly " + std::to_string(-(Mate - 1)) + rest);
    }
    const auto engine = std::make_unique<Engine>(OnlyTable);
    searchTo(*engine, 2, stalemate);
    const auto hit = engine->table.probe(after(stalemate, {makeMove(38, 46)}).key(), 1);
    REQUIRE(hit.has_value());
    CHECK(hit->score == 0);
    CHECK(hit->depth == 1);
}

TEST_CASE("every search makes older entries less valuable") {
    // If the planted entry counted as new, it would be kept, because it is much deeper.
    const Position root = fromFen("7k/8/8/8/8/p1p1p1p1/P1P1P1P1/3K4 w - - 0 90");
    const auto engine = std::make_unique<Engine>(OnlyTable);
    for (const Move ours : {D1e1, D1c1})
        for (const Move theirs : {H8g8, H8h7, H8g7}) {
            const Position pos = after(root, {ours, theirs});
            engine->table.store(pos.key(), 0, Move{}, 0, evaluate(pos), 100, Bound::Lower);
        }
    searchTo(*engine, 2, root);
    int shallow = 0, upperOrLower = 0;
    for (const Move ours : {D1e1, D1c1})
        for (const Move theirs : {H8g8, H8h7, H8g7}) {
            const auto hit = engine->table.probe(after(root, {ours, theirs}).key(), 2);
            REQUIRE(hit.has_value());
            shallow += hit->depth == 0;
            upperOrLower += hit->depth == 0 && hit->bound != Bound::Exact;
        }
    CHECK(shallow >= 4);  // the three after d1e1, and at least one after d1c1
    CHECK(upperOrLower >= 1);
}

static void checkStoppedSearches(Features features) {
    const Position pos = fromFen("8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1");
    MoveList legal;
    generateLegal(pos, legal);
    const auto engine = std::make_unique<Engine>(features);
    auto entries = [&] {  // the root, then every position after one move
        std::vector<std::string> all{text(engine->table.probe(pos.key(), 0))};
        for (int i = 0; i < legal.size; ++i)
            all.push_back(text(engine->table.probe(after(pos, {legal.moves[i]}).key(), 1)));
        return all;
    };
    const Outcome one = searchTo(*engine, 1, pos);
    const std::vector<std::string> finished = entries();
    engine->table.clear();
    engine->searcher.newGame();
    const std::uint64_t both = searchTo(*engine, 2, pos).result.nodes;
    REQUIRE(std::count(finished.begin(), finished.end(), "miss") == 0);

    for (std::uint64_t nodes = 1; nodes < both; ++nodes) {
        CAPTURE(nodes);
        engine->table.clear();
        engine->searcher.newGame();
        Limits limits;
        limits.depth = 2;
        limits.nodes = nodes;
        searchWith(*engine, pos, limits);
        const std::vector<std::string> found = entries();
        if (nodes > one.result.nodes) {
            CHECK(found[0] == finished[0]);
        } else {
            CHECK(found[0] == "miss");
            for (std::size_t i = 1; i < found.size(); ++i) CHECK((found[i] == "miss" || found[i] == finished[i]));
        }
    }
}

TEST_CASE("a stopped search stores nothing for the nodes it did not finish") {
    checkStoppedSearches(OnlyTable);
    checkStoppedSearches(TableAndZeroWindow);
}

TEST_CASE("killers of two half-moves with the same side to move are separate") {
    // Every move reaches the 50-move draw, and the first one tried is kept.
    const Position pos = fromFen("8/p7/P6k/8/8/1K6/8/8 b - - 99 90");
    const Move h6h7 = makeMove(47, 55);
    const auto engine = std::make_unique<Engine>();
    Searcher& s = engine->searcher;
    auto firstAt = [&](int ply) {
        CHECK(Inside::search(s, pos, 1, -Infinite, Infinite, ply) == 0);
        return toText(Inside::frame(s, ply).line[0]);
    };
    Inside::prepare(s, 5);
    MoveList quiets;
    quiets.add(h6h7);
    Inside::recordCutoff(s, pos, quiets, 1, 3);
    CHECK(Inside::frame(s, 3).killers[0] == h6h7);
    CHECK(Inside::frame(s, 1).killers[0] == Move{});
    s.newGame();  // forgets the history, which would hide the difference
    for (const int ply : {1, 3}) {
        Inside::prepare(s, 5);
        Inside::frame(s, ply).killers[0] = h6h7;
        CHECK(firstAt(ply) == "h6h7");
        CHECK(firstAt(4 - ply) == "h6g5");
    }
}

TEST_CASE("the move from Table is tried first") {
    // Every line reaches the 50-move draw, and the first of equal moves is kept.
    auto forEachMove = [](const Position& pos, auto check) {
        MoveList legal;
        generateLegal(pos, legal);
        REQUIRE(legal.size > 1);
        for (int i = 0; i < legal.size; ++i) {
            CAPTURE(toText(legal.moves[i]));
            check(*std::make_unique<Engine>(OnlyTable), legal.moves[i]);
        }
    };
    const Position root = fromFen("7k/8/8/8/3K4/8/8/R7 w - - 99 90");
    forEachMove(root, [&](Engine& engine, Move m) {
        plantMove(engine.table, root, m);
        CHECK(searchTo(engine, 1, root).result.best == m);
    });

    // In the main search below the root
    const Position two = fromFen("8/8/8/4k3/8/8/8/R3K3 w - - 98 90");
    const Position reply = after(two, {searchTo(1, two).result.best});
    forEachMove(reply, [&](Engine& engine, Move m) {
        plantMove(engine.table, reply, m);
        CHECK(searchTo(engine, 2, two).infos.back().line == std::vector<Move>{searchTo(1, two).result.best, m});
    });

    // In quiescence: the check on a8 saves White, who is a rook down.
    const Position down = fromFen("7k/8/8/8/8/1K6/6rr/R7 w - - 98 90");
    const Move a1a8 = makeMove(0, 56);
    forEachMove(after(down, {a1a8}), [&](Engine& engine, Move m) {
        plantMove(engine.table, after(down, {a1a8}), m);
        CHECK(searchTo(engine, 1, down).infos.back().line == std::vector<Move>{a1a8, m});
    });
}

TEST_CASE("at the root, the previous best move goes before the move from Table") {
    const Position pos = fromFen("7k/8/8/8/3K4/8/8/R7 w - - 98 90");  // depth 1 likes a1a7, at depth 2 all are equal
    const auto engine = std::make_unique<Engine>(OnlyTable);
    Limits limits;
    limits.depth = 2;
    const std::atomic<bool> stop = false;
    const SearchResult result = engine->searcher.run(pos, {}, limits, stop, [&](const SearchInfo& info) {
        if (info.depth == 1) plantMove(engine->table, pos, makeMove(0, 1));
    });
    CHECK(result.depth == 2);
    CHECK(toText(result.best) == "a1a7");
}

TEST_CASE("a bad move planted in Table is never played") {
    // Random numbers, and moves that leave the king in check, in the first two half-moves.
    SplitMix64 random{1};
    for (const char* fen : {"r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
                            "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
                            "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
                            "4k3/8/8/8/8/8/4r3/3RK3 w - - 0 1"}) {
        CAPTURE(fen);
        const Position root = fromFen(fen);
        const int expected = searchTo(2, root).result.score;
        for (int round = 0; round < 10; ++round) {
            const auto engine = std::make_unique<Engine>(OnlyTable);
            auto plantBad = [&](const Position& pos) {
                Move bad{std::uint16_t(random.next())};
                MoveList moves;
                generate(pos, Gen::All, moves);
                for (int i = 0; i < moves.size && round % 2; ++i)
                    if (!Position(pos).play(moves.moves[i])) bad = moves.moves[i];
                if (!isLegal(pos, bad)) plantMove(engine->table, pos, bad);
            };
            plantBad(root);
            MoveList legal;
            generateLegal(root, legal);
            for (int i = 0; i < legal.size; ++i) plantBad(after(root, {legal.moves[i]}));

            const Outcome outcome = searchTo(*engine, 2, root);
            CHECK(outcome.result.score == expected);
            for (const SearchInfo& info : outcome.infos) {
                Position pos = root;
                REQUIRE(!info.line.empty());
                for (const Move m : info.line) {
                    REQUIRE(isLegal(pos, m));
                    pos.play(m);
                }
            }
        }
    }
}

// White plays one of five king moves: d1c1, d1e1, d1c2, d1d2, d1e2. Black can then take h5, or play h6g5, h6g7 or h6h7,
// in this order. Planted evaluations say what each answer is worth to White at depth 2: 50 for all of them after d1c1,
// and `worth` after the other four. An answer worth 50 or less refutes the king move. Returns the answers that refuted
// those four, which is the first one tried of those that could. `fromTable` is Table's move for Black.
static std::string refutations(const int (&worth)[4][4], Engine& engine, Move fromTable = {}) {
    const Position root = fromFen("8/8/7k/p6P/P7/8/8/3K4 w - - 0 1");
    const Move ours[] = {makeMove(3, 2), makeMove(3, 4), makeMove(3, 10), makeMove(3, 11), makeMove(3, 12)};
    const Move theirs[] = {makeMove(47, 39), makeMove(47, 38), makeMove(47, 54), makeMove(47, 55)};
    auto plantEval = [&](const Position& pos, int eval, Move m = {}) {
        engine.table.store(pos.key(), 0, m, MateBound - 1, eval, 0, Bound::Upper);
    };
    engine.table.clear();
    for (int i = 0; i < 5; ++i) {
        // So d1c1 is best at depth 1, and comes first at depth 2.
        plantEval(after(root, {ours[i]}), i == 0 ? -100 : 0, fromTable);
        for (int j = 0; j < 4; ++j) plantEval(after(root, {ours[i], theirs[j]}), i == 0 ? 50 : worth[i - 1][j]);
    }
    const Outcome outcome = searchTo(engine, 2, root);
    CHECK(toText(outcome.infos[0].line[0]) == "d1c1");
    CHECK(toText(outcome.result.best) == "d1c1");
    std::string found;
    for (int i = 1; i < 5; ++i) {
        const auto hit = engine.table.probe(after(root, {ours[i]}).key(), 1);
        REQUIRE(hit.has_value());
        found += (i > 1 ? " " : "") + toText(hit->move);
    }
    return found;
}

static std::string refutations(const int (&worth)[4][4]) {
    return refutations(worth, *std::make_unique<Engine>(OnlyTable));
}

TEST_CASE("quiet moves that refuted a sibling are tried first, the newest before the one before it") {
    CHECK(refutations({{90, 0, 0, 0}, {90, 0, 0, 0}, {90, 0, 0, 0}, {90, 0, 0, 0}}) == "h6g5 h6g5 h6g5 h6g5");
    CHECK(refutations({{90, 90, 90, 0}, {90, 0, 0, 0}, {90, 0, 0, 0}, {90, 0, 0, 0}}) == "h6h7 h6h7 h6h7 h6h7");
    // h7, then g7. Both could refute the third move, and g7 is newer.
    CHECK(refutations({{90, 90, 90, 0}, {90, 90, 0, 90}, {90, 0, 0, 0}, {90, 0, 0, 0}}) == "h6h7 h6g7 h6g7 h6g7");
    // The older one goes before moves that never refuted anything. That g7 did it twice does not push h7 out.
    CHECK(refutations({{90, 90, 90, 0}, {90, 90, 0, 90}, {90, 0, 0, 0}, {90, 0, 90, 0}}) == "h6h7 h6g7 h6g7 h6h7");
    // When the older one works again, it becomes the newer one, and the other one stays.
    CHECK(refutations({{90, 90, 90, 0}, {90, 90, 0, 90}, {90, 0, 90, 0}, {90, 0, 0, 0}}) == "h6h7 h6g7 h6h7 h6h7");
    CHECK(refutations({{90, 90, 90, 0}, {90, 90, 0, 90}, {90, 0, 90, 0}, {90, 0, 0, 90}}) == "h6h7 h6g7 h6h7 h6g7");
    // Only the last two are kept.
    CHECK(refutations({{90, 90, 90, 0}, {90, 90, 0, 90}, {90, 0, 90, 90}, {90, 90, 0, 0}}) == "h6h7 h6g7 h6g5 h6g7");
}

TEST_CASE("a capture that refuted a sibling does not push out a quiet move") {
    CHECK(refutations({{90, 90, 90, 0}, {90, 90, 0, 90}, {0, 90, 90, 90}, {90, 0, 90, 0}}) == "h6h7 h6g7 h6h5 h6h7");
}

TEST_CASE("a new search does not know what refuted moves in the search before it") {
    const auto engine = std::make_unique<Engine>(OnlyTable);
    CHECK(refutations({{90, 90, 90, 0}, {90, 90, 0, 90}, {90, 90, 0, 0}, {90, 90, 0, 0}}, *engine) ==
          "h6h7 h6g7 h6g7 h6g7");
    engine->searcher.newGame();  // forgets the history too, which would hide the difference
    CHECK(refutations({{90, 0, 0, 0}, {90, 0, 0, 0}, {90, 0, 0, 0}, {90, 0, 0, 0}}, *engine) ==
          "h6g5 h6g5 h6g5 h6g5");
}

// The black king's move that is tried first in a new search. Every move reaches the 50-move draw, and the first one
// tried is kept. Without any history, that is the first possible one of h6g5, h6h5, h6g6, h6g7 and h6h7.
static std::string firstTried(Engine& engine, const std::string& board = "8/8/7k/8/8/1K6/8/8") {
    engine.table.clear();
    return toText(searchTo(engine, 1, fromFen(board + " b - - 99 90")).result.best);
}

TEST_CASE("history: a quiet move that ended a node goes first in the next search, until a new game") {
    const auto engine = std::make_unique<Engine>(OnlyTable);
    CHECK(firstTried(*engine) == "h6g5");
    refutations({{90, 90, 90, 0}, {90, 90, 90, 0}, {90, 90, 90, 0}, {90, 90, 90, 0}}, *engine);
    CHECK(firstTried(*engine) == "h6h7");
    engine->searcher.newGame();
    CHECK(firstTried(*engine) == "h6g5");
}

TEST_CASE("history: only quiet moves that were searched before the one that ended the node go down") {
    // In the first node h6h5, a capture, and h6g5 are searched, h6g6 is illegal, h6g7 ends the node, h6h7 is not tried.
    const auto engine = std::make_unique<Engine>(OnlyTable);
    refutations({{90, 90, 0, 90}, {90, 90, 0, 90}, {90, 90, 0, 90}, {90, 90, 0, 90}}, *engine);
    CHECK(firstTried(*engine) == "h6g7");
    CHECK(firstTried(*engine, "8/8/5P1k/8/5N2/1K6/8/8") == "h6h7");  // or h6g5
    CHECK(firstTried(*engine, "8/8/5P1k/R7/8/1K6/8/8") == "h6g6");   // or h6h7
    CHECK(firstTried(*engine, "8/8/R6k/8/8/1K6/8/6R1") == "h6h5");   // or h6h7
}

TEST_CASE("history: a capture that ended a node changes nothing, also after a quiet move") {
    // h6g5 is the move from Table, so it is searched before h6h5.
    const auto engine = std::make_unique<Engine>(OnlyTable);
    refutations({{0, 90, 90, 90}, {0, 90, 90, 90}, {0, 90, 90, 90}, {0, 90, 90, 90}}, *engine, makeMove(47, 38));
    CHECK(firstTried(*engine) == "h6g5");
}

TEST_CASE("both killers go before a quiet move with a better history") {
    const auto engine = std::make_unique<Engine>(OnlyTable);
    const int onlyG5[4][4] = {{90, 0, 90, 90}, {90, 0, 90, 90}, {90, 0, 90, 90}, {90, 0, 90, 90}};
    refutations(onlyG5, *engine);
    refutations(onlyG5, *engine);
    // h6g5 could refute the last two moves. In both, its history is still the best.
    CHECK(refutations({{90, 90, 90, 0}, {90, 90, 0, 90}, {90, 0, 0, 0}, {90, 0, 90, 0}}, *engine) ==
          "h6h7 h6g7 h6g7 h6h7");
}

TEST_CASE("history is halved at the start of each search") {
    // h6h7 ends two nodes at depth 1, so it has 150 + 150 - 150 * 150 / 16384 = 299. Halved 8 times, 1 is left.
    const auto engine = std::make_unique<Engine>(OnlyTable);
    refutations({{90, 90, 90, 0}, {90, 90, 90, 0}, {0, 90, 90, 90}, {0, 90, 90, 90}}, *engine);
    int searches = 0;
    while (searches < 20 && firstTried(*engine) == "h6h7") ++searches;
    CHECK(searches == 8);
}

TEST_CASE("continuation history: which entries a cutoff changes") {
    // e1g1 and b7b8n fail, and then a1a2 ends the node. Castling counts for the king, and b7b8n for the pawn.
    const Position root = fromFen("r3k2r/1P4P1/8/8/8/8/1p4p1/R3K2R w KQkq - 0 1");
    struct Entry { PieceType type; Square to; int sign; };
    const Entry entries[] = {{King, 6, -1}, {Pawn, 57, -1}, {Rook, 8, 1}};
    for (const Color us : {White, Black}) {
        const int flip = us == White ? 0 : 56;
        const Position pos = us == White ? root : swapColors(root);
        MoveList quiets;
        quiets.add(makeMove(4 ^ flip, 6 ^ flip, Castling));
        quiets.add(makeMove(49 ^ flip, 57 ^ flip, Promotion, Knight));
        quiets.add(makeMove(0 ^ flip, 8 ^ flip));
        const Color them = opposite(us);
        for (const int ply : {0, 1, 2, 3, 50})
            for (const bool passBefore : {false, true})  // 2 back, and `passLast` is 1 back
                for (const bool passLast : {false, true}) {
                    CAPTURE(us);
                    CAPTURE(ply);
                    CAPTURE(passBefore);
                    CAPTURE(passLast);
                    const auto engine = std::make_unique<Engine>();
                    Searcher& s = engine->searcher;
                    if (ply >= 1) {
                        Inside::frame(s, ply - 1).current = passLast ? Move{} : makeMove(10, 27);
                        Inside::frame(s, ply - 1).piece = makePiece(them, Bishop);
                    }
                    if (ply >= 2) {
                        Inside::frame(s, ply - 2).current = passBefore ? Move{} : makeMove(12, 45);
                        Inside::frame(s, ply - 2).piece = makePiece(us, Queen);
                    }
                    const auto expected = std::make_unique<ContinuationHistory[]>(1);
                    for (int time = 0; time < 2; ++time) {
                        Inside::recordCutoff(s, pos, quiets, 3, ply);
                        for (const auto& [type, to, sign] : entries) {
                            const Piece piece = makePiece(us, type);
                            if (ply >= 1 && !passLast)
                                updateHistory(expected[0][makePiece(them, Bishop)][27][piece][to ^ flip], 450 * sign);
                            if (ply >= 2 && !passBefore)
                                updateHistory(expected[0][makePiece(us, Queen)][45][piece][to ^ flip], 450 * sign);
                        }
                    }
                    CHECK(std::memcmp(expected.get(), Inside::continuation(s), sizeof(ContinuationHistory)) == 0);
                    // The move order reads the same two places.
                    const bool none[] = {ply < 1 || passLast, ply < 2 || passBefore};
                    CHECK((Inside::followUps(s, ply, 1) == nullptr) == none[0]);
                    CHECK((Inside::followUps(s, ply, 2) == nullptr) == none[1]);
                }
    }
}

TEST_CASE("continuation history: the search notes every move that it searches, and the piece") {
    // Stops searches at many places. The first two half-moves there must be the ones that were noted. (Deeper ones may
    // be left from an earlier line.) Quiescence notes nothing, but it never starts at the root. So after the root, only
    // quiet moves and passes are looked at.
    int seen[2] = {}, passes = 0, positions = 0;
    const auto engine = std::make_unique<Engine>(Features{});
    Searcher& s = engine->searcher;
    playRandomGames([&](const Position&, Move, const Position& root) {
        if (++positions % 40 != 0) return;
        for (const std::uint64_t nodes : {300, 1000, 1700, 3100}) {
            Limits limits;
            limits.nodes = nodes;
            limits.depth = 12;
            if (searchWith(*engine, root, limits).result.nodes != nodes) return;  // the game is over
            Position pos = root;
            for (int ply = 0; ply < 2; ++ply) {
                const std::uint64_t key = Inside::key(s, ply + 1);
                const Frame& frame = Inside::frame(s, ply);
                Position passed = pos;
                if (!pos.inCheck()) passed.playNull();
                if (!pos.inCheck() && passed.key() == key) {
                    REQUIRE(frame.current == Move{});
                    ++passes;
                    pos = passed;
                    continue;
                }
                MoveList moves;
                generateLegal(pos, moves);
                const Move* const m = std::find_if(moves.moves, moves.moves + moves.size, [&](Move other) {
                    return after(pos, {other}).key() == key;
                });
                if (m == moves.moves + moves.size) break;  // from an earlier line
                if (ply == 0 || (!pos.inCheck() && !isNoisy(pos, *m))) {
                    CAPTURE(ply);
                    REQUIRE(frame.current == *m);
                    REQUIRE(frame.piece == pos.pieceOn(m->from()));
                    ++seen[ply];
                }
                pos = after(pos, {*m});
            }
        }
    });
    for (const int count : seen) CHECK(count > 50);
    CHECK(passes > 0);
}

TEST_CASE("continuation history: a node tries first what did well after the last two moves") {
    // Every line of 3 half-moves reaches the 50-move draw, and the first one tried is kept.
    const Position root = fromFen("8/p7/P6k/8/8/2K5/8/8 w - - 97 90");
    const Piece king = makePiece(White, King), theirKing = makePiece(Black, King);
    auto lineAfter = [&](const std::function<void(ContinuationHistory&)>& set) {
        const auto engine = std::make_unique<Engine>();
        set(Inside::continuation(engine->searcher));
        return searchTo(*engine, 3, root).infos.back().line;
    };
    const std::vector<Move> usual = lineAfter([](ContinuationHistory&) {});
    REQUIRE(usual.size() == 3);
    MoveList moves;
    generateLegal(after(root, {usual[0], usual[1]}), moves);
    std::vector<Square> others;  // of the third move
    for (int i = 0; i < moves.size; ++i)
        if (moves.moves[i] != usual[2]) others.push_back(moves.moves[i].to());
    REQUIRE(others.size() >= 3);
    const Square a = others[0], b = others[1], c = others[2], before = usual[0].to(), last = usual[1].to();
    auto third = [&](const std::function<void(ContinuationHistory&)>& set) {
        const std::vector<Move> line = lineAfter(set);
        CHECK(line[0] == usual[0]);
        CHECK(line[1] == usual[1]);
        return line[2].to();
    };
    CHECK(third([&](ContinuationHistory& h) { h[theirKing][last][king][b] = 8000; }) == b);
    CHECK(third([&](ContinuationHistory& h) { h[king][before][king][b] = 8000; }) == b);
    CHECK(third([&](ContinuationHistory& h) {
        h[theirKing][last][king][a] = 8000;
        h[king][before][king][b] = 8000;
        h[theirKing][last][king][c] = h[king][before][king][c] = 5000;
    }) == c);
    // Not after another move, or another piece
    CHECK(third([&](ContinuationHistory& h) {
        for (int piece = 0; piece < 12; ++piece)
            for (Square to = 0; to < 64; ++to)
                if (!(piece == theirKing && to == last) && !(piece == king && to == before))
                    h[piece][to][king][b] = 8000;
    }) == usual[2].to());
}

TEST_CASE("continuation history is halved at the start of each search, and cleared by a new game") {
    const auto engine = std::make_unique<Engine>();
    ContinuationHistory& history = Inside::continuation(engine->searcher);
    history[0][0][0][0] = 1001;
    history[11][63][11][63] = -1001;
    history[3][20][8][41] = 1;
    searchTo(*engine, 1, Position::start());
    CHECK(history[0][0][0][0] == 500);
    CHECK(history[11][63][11][63] == -500);
    CHECK(history[3][20][8][41] == 0);
    engine->searcher.newGame();
    const auto empty = std::make_unique<ContinuationHistory[]>(1);
    CHECK(std::memcmp(empty.get(), history, sizeof history) == 0);
}

TEST_CASE("after a new game, the same searches in the same Searcher visit the same positions") {
    const auto engine = std::make_unique<Engine>(Features{});
    auto total = [&] {
        engine->table.clear();
        std::uint64_t nodes = 0;
        int positions = 0;
        playRandomGames([&](const Position&, Move, const Position& pos) {
            if (++positions % 200 == 0) nodes += searchTo(*engine, 5, pos).result.nodes;
        });
        return nodes;
    };
    const std::uint64_t first = total();
    CHECK(total() != first);
    engine->searcher.newGame();
    CHECK(total() == first);
}

TEST_CASE("quiescence orders the ways out of check by history") {
    // The check on a6 saves White, who is a rook down. Every answer reaches the 50-move draw, and the first is kept.
    const Position pos = fromFen("8/8/7k/8/8/1K6/6rr/R7 w - - 98 90");
    const auto engine = std::make_unique<Engine>(OnlyTable);
    auto answer = [&] {
        engine->table.clear();
        const std::vector<Move> line = searchTo(*engine, 1, pos).infos.back().line;
        REQUIRE(line.size() == 2);
        CHECK(toText(line[0]) == "a1a6");
        return toText(line[1]);
    };
    CHECK(answer() != "h6h7");
    // It does not look at continuation history.
    for (auto& to : Inside::continuation(engine->searcher))
        for (auto& followUps : to) followUps[makePiece(Black, King)][55] = 16384;
    CHECK(answer() != "h6h7");
    refutations({{90, 90, 90, 0}, {90, 90, 90, 0}, {90, 90, 90, 0}, {90, 90, 90, 0}}, *engine);
    CHECK(answer() == "h6h7");
}

TEST_CASE("quiescence does not change the history") {
    // At depth 1 all but the root is quiescence, and the root always looks at every move.
    const auto used = std::make_unique<Engine>();
    int positions = 0;
    playRandomGames([&](const Position&, Move, const Position& pos) {
        if (++positions % 20 == 0) searchTo(*used, 1, pos);
    });
    const Position pos = fromFen("r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10");
    const std::uint64_t fresh = searchTo(4, pos).result.nodes;
    CHECK(searchTo(*used, 4, pos).result.nodes == fresh);
    CHECK(searchTo(*used, 4, pos).result.nodes != fresh);  // but the main search does
}

TEST_CASE("each half-move has its own refutations") {
    // At depth 3, White plays two king moves. Each of c3b2, c3d2, c3b4 and c3d4 leads to a square that no other first
    // move can reach. Only these squares are worth anything to White, depending on the answer: h6h5, h6g5, h6g7, h6h7.
    // An answer that does not refute White is itself refuted by the second king move. If those moves were kept in the
    // same place as Black's, they would push out h6g7, and h6g5 would refute c3d4.
    struct Line {
        Move first, second;
        int worth[4];
        std::string_view refutation;
    };
    const Line lines[] = {
        {makeMove(18, 9), makeMove(9, 0), {50, 50, 50, 50}, ""},  // the best line
        {makeMove(18, 11), makeMove(11, 4), {90, 90, 0, 90}, "h6g7"},
        {makeMove(18, 25), makeMove(25, 32), {90, 90, 90, 0}, "h6h7"},
        {makeMove(18, 27), makeMove(27, 36), {90, 0, 0, 90}, "h6g7"},
    };
    const Move answers[] = {makeMove(47, 39), makeMove(47, 38), makeMove(47, 54), makeMove(47, 55)};
    const Position root = fromFen("8/p7/P6k/7P/8/2K5/8/8 w - - 0 1");
    const auto engine = std::make_unique<Engine>(OnlyTable);
    // Plants an evaluation for the position, and for all that can follow by captures.
    std::function<void(const Position&, int)> plant = [&](const Position& pos, int forWhite) {
        const int eval = pos.sideToMove() == White ? forWhite : -forWhite;
        engine->table.store(pos.key(), 0, Move{}, MateBound - 1, eval, 0, Bound::Upper);
        MoveList moves;
        generateLegal(pos, moves);
        for (int i = 0; i < moves.size; ++i)
            if (isNoisy(pos, moves.moves[i])) plant(after(pos, {moves.moves[i]}), forWhite);
    };
    MoveList firsts;
    generateLegal(root, firsts);
    // At depths 1 and 2, c3b2 is best, and only a capture refutes the others, so nothing is remembered.
    for (int i = 0; i < firsts.size; ++i) {
        const Move first = firsts.moves[i];
        const bool best = first == lines[0].first;
        plant(after(root, {first}), best ? 100 : 0);
        for (int j = 0; j < 4; ++j) plant(after(root, {first, answers[j]}), best ? 50 : j == 0 ? 0 : 90);
    }
    Limits limits;
    limits.depth = 3;
    const std::atomic<bool> stop = false;
    engine->searcher.run(root, {}, limits, stop, [&](const SearchInfo& info) {
        CHECK(info.line[0] == lines[0].first);
        if (info.depth != 2) return;
        engine->table.clear();
        for (int i = 0; i < firsts.size; ++i)
            for (int j = 0; j < 4; ++j) {
                const Position answered = after(root, {firsts.moves[i], answers[j]});
                MoveList seconds;
                generateLegal(answered, seconds);
                for (int k = 0; k < seconds.size; ++k) plant(after(answered, {seconds.moves[k]}), -900);
            }
        for (const Line& line : lines)
            for (int j = 0; j < 4; ++j) plant(after(root, {line.first, answers[j], line.second}), line.worth[j]);
    });
    for (const Line& line : lines) {
        CAPTURE(toText(line.first));
        const auto hit = engine->table.probe(after(root, {line.first}).key(), 1);
        REQUIRE(hit.has_value());
        if (!line.refutation.empty()) CHECK(toText(hit->move) == line.refutation);
    }

    // The more depth was left, the more history changes. These nodes had 2, so each change is 300: h6g7 has 300, then
    // -5 as it fails before h6h7, then 295. Halved 8 times, 1 is left. At 150 each, it would be 7 times.
    int searches = 0;
    while (searches < 20 && firstTried(*engine) == "h6g7") ++searches;
    CHECK(searches == 8);
}

// Searches `root` to depth 1, `m` first and so with an open window. Returns what quiescence stored after `m`.
static std::string quiescenceAfter(const char* fen, Move m, Features features, Move tableMove = {}) {
    const Position root = fromFen(fen);
    const auto engine = std::make_unique<Engine>(features);
    plantMove(engine->table, root, m);
    if (tableMove != Move{}) plantMove(engine->table, after(root, {m}), tableMove);
    searchTo(*engine, 1, root);
    return text(engine->table.probe(after(root, {m}).key(), 1));
}

TEST_CASE("quiescence skips captures that lose material, but not in check, and not with shortcuts off") {
    // d4 covers e5, so f7e5 seems to lose a knight for a pawn. In fact d4 is pinned, so it wins the pawn.
    const char* const quiet = "3r2k1/5n2/8/4P3/3P4/2P5/8/2K5 w - - 0 1";
    const Move c1d1 = makeMove(2, 3), f7e5 = makeMove(53, 36);
    const std::string eval = std::to_string(evaluate(after(fromFen(quiet), {c1d1})));
    CHECK(quiescenceAfter(quiet, c1d1, OnlyTable).starts_with("f7e5, exactly "));
    CHECK(quiescenceAfter(quiet, c1d1, OnlyShortcuts) == "0000, exactly " + eval + ", eval " + eval + ", depth 0");
    CHECK(quiescenceAfter(quiet, c1d1, Features{}).starts_with("0000, exactly " + eval));
    // The move from Table is searched anyway: it was the best one in an earlier search.
    CHECK(quiescenceAfter(quiet, c1d1, OnlyShortcuts, f7e5) == quiescenceAfter(quiet, c1d1, OnlyTable));

    // The same capture, now as an answer to the check from e5.
    const char* const check = "3r4/5n2/5k2/8/3PP3/2P5/8/3K4 w - - 0 1";
    for (const Features features : {OnlyTable, OnlyShortcuts, Features{}})
        CHECK(quiescenceAfter(check, makeMove(28, 36), features).starts_with("f7e5, exactly "));
}

TEST_CASE("in check, the search goes one half-move deeper") {
    // Black is in check. After a8a7, h8h7 is check again. Table shows the depth of each of these three nodes.
    const Position root = fromFen("k6R/8/8/8/8/8/8/K7 b - - 0 1");
    const Move a8a7 = makeMove(56, 48), h8h7 = makeMove(63, 55);
    auto depths = [&](int depth, Features features) {
        const auto engine = std::make_unique<Engine>(features);
        searchTo(*engine, depth, root);
        std::string found;
        for (const Position& pos : {root, after(root, {a8a7}), after(root, {a8a7, h8h7})}) {
            const auto hit = engine->table.probe(pos.key(), 0);
            found += hit ? std::to_string(hit->depth) + " " : "- ";
        }
        return found;
    };
    CHECK(depths(1, OnlyTable) == "1 0 - ");
    CHECK(depths(2, OnlyTable) == "2 1 0 ");
    CHECK(depths(1, OnlyShortcuts) == "2 1 0 ");  // no more from twice the root's depth on
    CHECK(depths(2, OnlyShortcuts) == "3 2 2 ");
}

TEST_CASE("in check, a hit needs the depth after the extension") {
    // d1d8 is mate. Table says that Black is fine after it. At depth 1, that node has depth 0, or 1 with the extension.
    const Position root = fromFen("6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1");
    const Move d1d8 = makeMove(3, 59);
    for (const Features features : {TableAndZeroWindow, Features{}})
        for (const int hitDepth : {0, 1}) {
            CAPTURE(features.shortcuts);
            CAPTURE(hitDepth);
            const auto engine = std::make_unique<Engine>(features);
            engine->table.store(after(root, {d1d8}).key(), 1, Move{}, 900, NoScore, hitDepth, Bound::Lower);
            CHECK((searchTo(*engine, 1, root).result.best == d1d8) == (features.shortcuts && hitDepth == 0));
        }
}

TEST_CASE("the longest possible line has 128 half-moves") {
    // A random game that starts in check and ends with a capture still possible. For Table, every other move than the
    // one played gets mated at once, so the search only follows the game. Checks take it further than the depth limit
    // of 127: both the main search and quiescence get to the end.
    struct Planted {
        std::uint64_t key;
        Move played;  // none after a move that was not played
        int eval;
    };
    const Position root = fromFen("4k3/pppppppp/8/8/8/3n4/PPPPPPPP/4K3 w - - 0 1");
    std::vector<Planted> planted;
    std::vector<Move> game;
    SplitMix64 random{4254};
    Position pos = root;
    while (game.size() < MaxPly) {
        MoveList legal;
        generateLegal(pos, legal);
        REQUIRE(legal.size > 0);
        const Move played = legal.moves[random.next() % std::uint64_t(legal.size)];
        planted.push_back({pos.key(), played, staticEval(pos)});
        for (int i = 0; i < legal.size; ++i) {
            const Position other = after(pos, {legal.moves[i]});
            if (legal.moves[i] != played) planted.push_back({other.key(), Move{}, staticEval(other)});
        }
        game.push_back(played);
        pos.play(played);
    }
    MoveList captures;
    generate(pos, Gen::Noisy, captures);
    REQUIRE(captures.size > 0);

    const auto engine = std::make_unique<Engine>(Features{});
    auto plant = [&] {
        for (const auto& [key, played, eval] : planted)
            if (played == Move{}) engine->table.store(key, 0, Move{}, Mate - 1, eval, MaxPly - 1, Bound::Lower);
            else engine->table.store(key, 0, played, MateBound - 1, eval, 0, Bound::Upper);  // as in plantMove
    };
    plant();
    const std::atomic<bool> stop = false;
    SearchInfo last;
    engine->searcher.run(root, {}, {}, stop, [&](const SearchInfo& info) {
        last = info;
        plant();  // quiescence may have replaced some
    });
    CHECK(last.depth == MaxPly - 1);
    CHECK(last.selDepth == MaxPly);
    CHECK(last.line == game);
}

TEST_CASE("the root's depth is the depth that is being searched, not the last one") {
    // Checks are possible here, and the limit on extensions depends on the root's depth.
    for (const char* fen : {"4k2r/7p/R7/3r2K1/8/1R6/P6P/8 w - - 9 11", "1R6/5kR1/8/8/1R6/8/6p1/2KRr3 b - - 4 16",
                            "7R/1b2k3/4R3/8/1q6/8/5K2/2R5 b - - 7 7", "B7/3k2R1/8/8/1r6/8/1R1nK3/8 b - - 2 11"}) {
        CAPTURE(fen);
        const SearchInfo one = searchTo(*std::make_unique<Engine>(Features{}), 1, fromFen(fen)).infos[0];
        const SearchInfo first = searchTo(*std::make_unique<Engine>(Features{}), 2, fromFen(fen)).infos[0];
        CHECK(first.nodes == one.nodes);
        CHECK(first.selDepth == one.selDepth);
    }
}

TEST_CASE("quiescence stops at 128 half-moves too") {
    // One half-move earlier, White still takes the queen.
    const Position pos = fromFen("7k/8/8/3q4/4P3/8/8/K7 w - - 0 1");
    const auto engine = std::make_unique<Engine>();
    for (const int ply : {MaxPly - 1, MaxPly}) {
        CAPTURE(ply);
        Inside::prepare(engine->searcher, MaxPly - 1);
        const int score = Inside::search(engine->searcher, pos, 0, -Infinite, Infinite, ply);
        CHECK((score == evaluate(pos)) == (ply == MaxPly));
        CHECK(Inside::nodes(engine->searcher) == (ply == MaxPly ? 1 : 2));
    }
}

TEST_CASE("the first window at the root is 25 to each side of the last score, from depth 5") {
    CHECK(firstWindow(4, 100) == FullWindow);
    CHECK(firstWindow(5, 100) == Window{75, 125});
    CHECK(firstWindow(MaxPly - 1, -10) == Window{-35, 15});
    // Not around a mate score
    CHECK(firstWindow(5, MateBound - 1) == Window{MateBound - 26, MateBound + 24});
    CHECK(firstWindow(5, -(MateBound - 1)) == Window{-(MateBound + 24), -(MateBound - 26)});
    for (const int score : {MateBound, Mate - 1, Mate}) {
        CHECK(firstWindow(5, score) == FullWindow);
        CHECK(firstWindow(5, -score) == FullWindow);
    }
}

TEST_CASE("a window that was missed gets twice as wide, on the side that was missed") {
    const Window first{75, 125};
    CHECK(widened(first, 75) == Window{25, 125});
    CHECK(widened(first, 125) == Window{75, 175});
    CHECK(widened(first, -Mate) == Window{25, 125});
    CHECK(widened(first, Mate) == Window{75, 175});
    CHECK(widened(widened(first, 0), 0) == Window{-75, 125});
    CHECK(widened(widened(first, 0), 200) == Window{25, 225});

    // It never leaves the full window, and gets there from any score, whichever side is missed.
    for (int score = -(MateBound - 1); score < MateBound; score += 97)
        for (const int sides : {0, 1, 2}) {  // always low, always high, in turn
            Window window = firstWindow(5, score);
            int misses = 0;
            for (; window != FullWindow && misses < 30; ++misses) {
                const bool low = sides == 0 || (sides == 2 && misses % 2 == 0);
                if (window.alpha == -Infinite && low) break;
                if (window.beta == Infinite && !low) break;
                const Window next = widened(window, low ? window.alpha : window.beta);
                REQUIRE(next.alpha >= -Infinite);
                REQUIRE(next.beta <= Infinite);
                REQUIRE((low ? next.beta == window.beta : next.alpha == window.alpha));
                REQUIRE((low ? next.alpha < window.alpha : next.beta > window.beta));
                window = next;
            }
            REQUIRE(misses < 30);
        }
}

// Searches with 20 node limits, from the end of depth - 1 to the end of `depth`. Each time the result must be the one of
// the depth before. Returns what Table then knows about the root at `depth`, once each.
static std::string whileSearching(const Position& root, int depth, Features features) {
    const Outcome full = searchTo(*std::make_unique<Engine>(features), depth, root);
    const SearchInfo before = full.infos[std::size_t(depth) - 2], end = full.infos[std::size_t(depth) - 1];
    std::string found;
    for (std::uint64_t nodes = before.nodes + 1; nodes <= end.nodes; nodes += (end.nodes - before.nodes) / 20 + 1) {
        CAPTURE(nodes);
        const auto engine = std::make_unique<Engine>(features);
        Limits limits;
        limits.nodes = nodes;
        const Outcome outcome = searchWith(*engine, root, limits);
        REQUIRE(int(outcome.infos.size()) == depth - 1);
        CHECK(outcome.result.nodes == nodes);
        CHECK(outcome.result.depth == depth - 1);
        CHECK(outcome.result.best == before.line[0]);
        CHECK(outcome.result.score == before.score);
        const auto hit = engine->table.probe(root.key(), 0);
        REQUIRE(hit.has_value());
        if (hit->depth < depth) continue;
        const std::string bound = hit->bound == Bound::Lower   ? "at least"
                                  : hit->bound == Bound::Upper ? "at most"
                                                               : "exactly";
        if (found.find(bound) == std::string::npos) found += bound;
    }
    return found;
}

TEST_CASE("the root is searched again if its score is outside the window, and only the last search counts") {
    // At depth 6, Black sees a pawn become a queen. At depth 5, the second one sees White's pawn do so.
    const Position better = fromFen("8/2K5/8/1p2p3/8/8/6k1/8 b - - 0 20");
    const Position worse = fromFen("8/7k/1P1pP3/8/2p5/6p1/1R4K1/8 b - - 0 19");
    CHECK(whileSearching(better, 6, OnlyShortcuts) == "at least");
    CHECK(whileSearching(worse, 5, OnlyShortcuts) == "at most");
    CHECK(whileSearching(worse, 4, OnlyShortcuts) == "");
    CHECK(whileSearching(better, 6, OnlyTable) == "");
    CHECK(whileSearching(worse, 5, OnlyTable) == "");
}

TEST_CASE("a mate far outside the window gets its exact score") {
    // The same scores as with the full window. Until the last depth, the score is only about the pieces.
    const struct { const char* fen; int depth, score; } cases[] = {
        {"8/6k1/7R/1R3K2/8/8/8/8 w - - 0 1", 6, Mate - 5},
        {"8/4P3/8/8/3Q2K1/8/8/5k2 b - - 0 1", 6, -(Mate - 6)},
    };
    for (const auto& [fen, depth, score] : cases) {
        CAPTURE(fen);
        const Outcome outcome = searchTo(*std::make_unique<Engine>(Features{}), depth, fromFen(fen));
        CHECK(outcome.result.score == score);
        CHECK(std::abs(outcome.infos[std::size_t(depth) - 2].score) < 2000);
        CHECK(outcome.infos.back().line.size() == std::size_t(Mate - std::abs(score)));
    }
}

TEST_CASE("shortcuts are for nodes off the main line, not in check, with no mate score in the window") {
    CHECK(allowsShortcuts(false, 50, 51));
    CHECK(!allowsShortcuts(false, 50, 52));
    CHECK(!allowsShortcuts(false, -Infinite, Infinite));
    CHECK(!allowsShortcuts(true, 50, 51));
    CHECK(allowsShortcuts(false, MateBound - 2, MateBound - 1));
    CHECK(!allowsShortcuts(false, MateBound - 1, MateBound));
    CHECK(allowsShortcuts(false, -(MateBound - 1), -(MateBound - 2)));
    CHECK(!allowsShortcuts(false, -MateBound, -(MateBound - 1)));
}

TEST_CASE("improving: our evaluation is above the one before, or that one is not known") {
    for (const int before : {-300, 0, 51}) {
        CAPTURE(before);
        CHECK(!isImproving(before - 1, before));
        CHECK(!isImproving(before, before));
        CHECK(isImproving(before + 1, before));
    }
    for (const int eval : {-5000, 0, 5000}) CHECK(isImproving(eval, NoScore));
}

TEST_CASE("reverse futility: far ahead means 80 for each depth left, or one less if improving, up to depth 6") {
    for (const int beta : {-300, 0, 51})
        for (int depth = 1; depth <= 6; ++depth)
            for (const bool improving : {false, true}) {
                CAPTURE(beta);
                CAPTURE(depth);
                CAPTURE(improving);
                const int limit = beta + 80 * (improving ? depth - 1 : depth);
                CHECK(!farAhead(depth, limit - 1, beta, improving));
                CHECK(farAhead(depth, limit, beta, improving));
                CHECK(farAhead(depth, limit + 1, beta, improving));
            }
    for (const bool improving : {false, true}) CHECK(!farAhead(7, 5000, 0, improving));
}

TEST_CASE("reverse futility ends a node that is far ahead, but not on the main line, and not with shortcuts off") {
    // The node has depth 1 and beta 51. Searching it finds -500 for White, so d1c1 is best only if the node is cut.
    auto best = [](int eval, int others, Features features) {
        return bestOf(searchNarrow(3, -500, [&](Table& table, const Position& node) {
            table.store(node.key(), 2, Move{}, MateBound - 1, eval, 0, Bound::Upper);
        }, 0, others, features));
    };
    // White is improving, so an evaluation of beta is enough.
    CHECK(best(50, 51, OnlyShortcuts) == "d1e1 50");
    CHECK(best(51, 51, OnlyShortcuts) == "d1c1 51");
    CHECK(best(5000, 51, OnlyTable) == "d1e1 50");
    CHECK(best(5000, 52, OnlyShortcuts) == "d1e1 50");  // the window is two points wide
}

TEST_CASE("reverse futility returns the evaluation, and stores nothing") {
    // White has d1e1 and d1c1. For the last depth, Black is made far ahead after d1c1 h8g8 and both answers to it.
    // h8g7 would lead back to the main line, so Table makes h8g8 the first answer to d1c1.
    const Position root = fromFen("7k/8/8/8/8/p1p1p1p1/P1P1P1P1/3K4 w - - 0 1");
    const Position answered = after(root, {D1c1, H8g8});
    const Position left = after(answered, {C1b1}), back = after(answered, {makeMove(2, 3)});
    const auto engine = std::make_unique<Engine>(Features{});
    Limits limits;
    limits.depth = 4;
    const std::atomic<bool> stop = false;
    engine->searcher.run(root, {}, limits, stop, [&](const SearchInfo& info) {
        if (info.depth != 3) return;
        REQUIRE(info.line[0] == D1e1);
        plantMove(engine->table, after(root, {D1c1}), H8g8);
        engine->table.store(left.key(), 0, Move{}, MateBound - 1, 200, 0, Bound::Upper);
        engine->table.store(back.key(), 0, Move{}, MateBound - 1, 300, 0, Bound::Upper);
    });
    CHECK(text(engine->table.probe(answered.key(), 0)).find(" at most -200, ") != std::string::npos);
    for (const Position& pos : {left, back}) CHECK(engine->table.probe(pos.key(), 0)->score == MateBound - 1);
}

TEST_CASE("null move: tried from depth 3, if not behind, not after a pass, and only with a piece") {
    const Position piece = fromFen("4k3/p7/8/8/8/8/P7/4K1N1 w - - 0 1");
    for (const int beta : {-300, 0, 51}) {
        CAPTURE(beta);
        CHECK(!triesPass(piece, 2, beta, beta, false));
        CHECK(triesPass(piece, 3, beta, beta, false));
        CHECK(triesPass(piece, 4, beta + 1, beta, false));
        CHECK(triesPass(piece, 20, beta + 1, beta, false));
        CHECK(!triesPass(piece, 3, beta - 1, beta, false));
        CHECK(!triesPass(piece, 3, beta, beta, true));
    }
    for (const std::string letter : {"N", "B", "R", "Q"}) {
        CAPTURE(letter);
        const Position ours = fromFen("4k3/p7/8/8/8/8/P7/" + letter + "3K3 w - - 0 1");
        CHECK(triesPass(ours, 3, 0, 0, false));
        CHECK(triesPass(swapColors(ours), 3, 0, 0, false));
        Position theirs = ours;
        theirs.playNull();  // now the side with only a pawn and a king is to move
        CHECK(!triesPass(theirs, 3, 0, 0, false));
    }
    CHECK(!triesPass(fromFen("4k3/p7/8/8/8/8/P7/4K3 w - - 0 1"), 3, 0, 0, false));
    CHECK(!triesPass(fromFen("4k2q/8/8/8/8/8/8/4K3 w - - 0 1"), 3, 0, 0, false));
}

TEST_CASE("null move: the depth after a pass") {
    const int expected[] = {-1, -1, 0, 1, 2, 2, 3, 4, 5, 5};  // from depth 3
    for (int depth = 3; depth <= 12; ++depth) {
        CAPTURE(depth);
        CHECK(depthAfterPass(depth) == expected[depth - 3]);
    }
}

// Each king can only step sideways, and nothing else can move. So a position that is reached with one pass is never
// reached without one.
static Position corridor(int whiteFile, int blackFile, Color toMove, bool bishops = true) {
    std::string top = bishops ? ".......b" : "........", bottom = bishops ? ".......B" : "........";
    top[blackFile] = 'k';
    bottom[whiteFile] = 'K';
    for (std::string* rank : {&top, &bottom})
        for (char& c : *rank)
            if (c == '.') c = '1';
    return fromFen(top + "/p1p1p1p1/P1P1P1P1/8/8/p1p1p1p1/P1P1P1P1/" + bottom +
                   (toMove == White ? " w - - 0 1" : " b - - 0 1"));
}

// Searches the corridor from kings on d1 and d8. For the last depth, Table settles almost every position off the main
// line, at 900 for the side to move, so leaving the planned lines is always bad. The main line is d1e1 d8e8 e1d1 e8d8,
// a repetition: 0. The other move is d1c1. Its line d8c8 c1b1 leads to `node`, where Black has `depth` left, a window
// from -1 to 0, and only moves that lose 900.
struct Corridor {
    std::unique_ptr<Engine> engine;
    Position node, passed, parent;  // passed: node after a pass. parent: before c1b1
    std::string planted;            // what Table had for `node`
    // What White gets in `parent`. That is what `node` returned, seen from the other side.
    std::string value() const { return text(engine->table.probe(parent.key(), 0)); }
};

static void plant(Table& table, const Position& pos, int score, int eval, int depth, Move m = {},
                  Bound bound = Bound::Exact) {
    table.store(pos.key(), 0, m, score, eval, depth, bound);
}

static Corridor searchCorridor(int depth, int eval, const std::function<void(Table&, const Corridor&)>& more,
                               Features features = {}, bool bishops = true) {
    auto at = [&](int whiteFile, int blackFile, Color toMove) {
        return corridor(whiteFile, blackFile, toMove, bishops);
    };
    Corridor c{std::make_unique<Engine>(features), at(1, 2, Black), at(1, 2, White), at(2, 2, White), {}};
    Table& table = c.engine->table;
    Limits limits;
    limits.depth = depth + 3;
    const std::atomic<bool> stop = false;
    const SearchResult result = c.engine->searcher.run(at(3, 3, White), {}, limits, stop, [&](const SearchInfo& info) {
        if (info.depth != depth + 2) return;
        REQUIRE(info.line[0] == D1e1);
        table.clear();
        // The main line. A pass would look very good for each side, but is not allowed there.
        const struct { int white, black; Color toMove; Move m; } line[] = {
            {3, 3, White, D1e1}, {4, 3, Black, makeMove(59, 60)}, {4, 4, White, makeMove(4, 3)},
            {3, 4, Black, makeMove(60, 59)}};
        for (const auto& [white, black, toMove, m] : line) {
            plant(table, at(white, black, toMove), 0, 5000, 0, m);
            plant(table, at(white, black, Color(1 - toMove)), -900, 0, 100);
        }
        plant(table, at(2, 3, Black), 0, -1, 0, makeMove(59, 58));  // after d1c1. The answer d8c8 comes first
        plant(table, at(2, 4, White), -900, 0, 100);                // the other answer always refutes d1c1
        plant(table, c.parent, 0, 0, 0, C1b1);  // with a move, so that it keeps all its depth
        plant(table, c.node, -900, eval, 0, Move{}, Bound::Upper);
        c.planted = text(table.probe(c.node.key(), 0));
        more(table, c);
        for (int white = 0; white < 7; ++white)
            for (int black = 0; black < 7; ++black)
                for (const Color toMove : {White, Black}) {
                    const Position pos = at(white, black, toMove);
                    if (!table.probe(pos.key(), 0)) plant(table, pos, 900, 5000, 100);
                }
    });
    CHECK(toText(result.best) == "d1e1");
    CHECK(result.score == 0);
    return c;
}

TEST_CASE("a score exactly on the lower edge of the window is a miss, because it comes without a best move") {
    // Only the kings can move, and the fifth half-move reaches the 50-move draw: 0. Until then the score is what Table
    // says, so 0 is the lower edge of the first window, or of the one after one miss, or after two.
    const Position root = fromFen("3k4/p1p1p1p1/P1P1P1P1/8/8/p1p1p1p1/P1P1P1P1/3K4 w - - 95 90");
    for (const int score : {25, 75, 175}) {
        CAPTURE(score);
        const auto engine = std::make_unique<Engine>(Features{});
        for (int white = 0; white < 8; ++white)
            for (int black = 0; black < 8; ++black)
                for (const Color toMove : {White, Black})
                    plant(engine->table, corridor(white, black, toMove, false), MateBound - 1,
                          toMove == White ? score : -score, 0, {}, Bound::Upper);
        const Outcome outcome = searchTo(*engine, 5, root);
        CHECK(outcome.infos[3].score == score);
        CHECK(outcome.infos[4].score == 0);
        CHECK(!outcome.infos[4].line.empty());
        CHECK(isLegal(root, outcome.result.best));
    }
}

TEST_CASE("null move: the position after a pass gets its own evaluation") {
    int passes = 0, positions = 0;
    playRandomGames([&](const Position&, Move, const Position& root) {
        if (++positions % 100 != 0) return;
        const auto engine = std::make_unique<Engine>(Features{});
        searchTo(*engine, 5, root);
        MoveList moves;
        generateLegal(root, moves);
        for (int i = 0; i < moves.size; ++i) {
            Position pos = after(root, {moves.moves[i]});
            if (pos.inCheck()) continue;
            pos.playNull();
            const auto hit = engine->table.probe(pos.key(), 2);
            if (!hit) continue;
            CAPTURE(pos.toFen());
            CHECK(hit->eval == evaluate(pos));
            ++passes;
        }
    });
    CHECK(passes > 100);
}

TEST_CASE("null move: a node that still wins after a pass ends there, and stores nothing") {
    auto passGives = [](int score) {
        return [score](Table& table, const Corridor& c) { plant(table, c.passed, -score, 0, 100); };
    };
    const std::string searched = "at least 900, ";  // the node was searched with real moves
    auto has = [](const Corridor& c, const std::string& part) {
        CAPTURE(c.value());
        CAPTURE(part);
        CHECK(c.value().find(part) != std::string::npos);
        return text(c.engine->table.probe(c.node.key(), 0)) == c.planted;
    };
    for (const int depth : {3, 4, 9}) {
        CAPTURE(depth);
        CHECK(has(searchCorridor(depth, 0, passGives(0)), "at most 0, "));
        CHECK(has(searchCorridor(depth, 0, passGives(70)), "at most -70, "));
        CHECK(has(searchCorridor(depth, 0, passGives(MateBound - 1)), "at most -900, "));  // c1d1 gives that
        CHECK(has(searchCorridor(depth, 0, passGives(Mate - 20)), "at most 0, "));  // not a mate score, but beta
        CHECK(!has(searchCorridor(depth, 0, passGives(-1)), searched));
        CHECK(!has(searchCorridor(depth, -1, passGives(70)), searched));
        CHECK(!has(searchCorridor(depth, 0, passGives(70), TableAndZeroWindow), searched));
        CHECK(!has(searchCorridor(depth, 0, passGives(70), {}, false), searched));
    }
    CHECK(!has(searchCorridor(2, 0, passGives(70)), searched));
}

TEST_CASE("null move: the position after a pass is searched to the reduced depth") {
    // From depth 9 it is 3. An entry with less depth is not used. Then every answer of White loses 900.
    for (const int depth : {2, 3}) {
        CAPTURE(depth);
        const Corridor c = searchCorridor(9, 0, [&](Table& table, const Corridor& k) {
            plant(table, k.passed, -70, 0, depth);
        });
        CAPTURE(c.value());
        CHECK(c.value().find(depth == 3 ? "at most -70, " : "at most -900, ") != std::string::npos);
    }
}

TEST_CASE("null move: never twice in a row") {
    // White looks ahead after Black's pass, and has 3 left. A second pass would lead back to `node` with nothing left,
    // where Table has -900 for Black. So White would seem to win, and Black's pass to fail.
    const Corridor c = searchCorridor(9, 0, [](Table& table, const Corridor& k) {
        plant(table, k.passed, 0, 60, 0);
    });
    CAPTURE(c.value());
    CHECK(c.value().find("at most -900, ") != std::string::npos);
}

TEST_CASE("null move: allowed again after a real move") {
    // Black tries a pass after d1c1, which fails, and then plays d8c8. There White can pass, and wins.
    std::string planted;
    const Corridor c = searchCorridor(3, 0, [&](Table& table, const Corridor& k) {
        plant(table, corridor(2, 3, Black), 0, 0, 0, makeMove(59, 58));
        plant(table, k.parent, 0, 1, 0);
        plant(table, corridor(2, 2, Black), -70, 0, 100);
        planted = k.value();
    });
    CHECK(c.value() == planted);  // so White's real moves were not searched
}

TEST_CASE("a stop during the search after a pass, or during any search of a late move, ends everything at once") {
    // In the first, White is a bishop ahead, so the 0 of a stopped search looks like a pass that failed.
    const struct { const char* fen; int depth; } cases[] = {
        {"3k4/p1p1p1p1/P1P1P1P1/8/8/p1p1p1p1/P1P1P1P1/3K3B w - - 0 1", 8},
        {"1K6/8/8/1p2p3/2r5/6k1/8/8 w - - 8 18", 5},  // late moves that do better than expected
    };
    for (const auto& [fen, depth] : cases) {
        const Position root = fromFen(fen);
        const auto engine = std::make_unique<Engine>(Features{});
        Limits limits;
        limits.depth = depth;
        const std::uint64_t all = searchWith(*engine, root, limits).result.nodes;
        for (limits.nodes = 1; limits.nodes < all; ++limits.nodes) {
            CAPTURE(limits.nodes);
            engine->table.clear();
            engine->searcher.newGame();
            CHECK(searchWith(*engine, root, limits).result.nodes == limits.nodes);
        }
    }
}

TEST_CASE("a repetition scores 0, also for a side that is far ahead") {
    // d1c1 d8c8 c1d1 c8d8 repeats the root, where White looks 5000 ahead.
    const Position before = corridor(3, 2, Black);
    const Corridor c = searchCorridor(2, 0, [&](Table& table, const Corridor& k) {
        plant(table, k.node, 900, 5000, 100);
        plant(table, before, 0, -1, 0);
    });
    CAPTURE(c.value());
    CHECK(c.value().find("at most 0, ") != std::string::npos);
    CHECK(text(c.engine->table.probe(before.key(), 0)).find("at least 0, ") != std::string::npos);
}

TEST_CASE("null move: the search after a pass has the window of this node") {
    // Table only knows that White gets at most 0 there. That is enough for a window from 0 to 1, not from -1 to 0.
    const Corridor c = searchCorridor(9, 0, [](Table& table, const Corridor& k) {
        plant(table, k.passed, 0, 0, 100, Move{}, Bound::Upper);
    });
    CAPTURE(c.value());
    CHECK(c.value().find("at most 0, ") != std::string::npos);
    // At least 1 is enough too, but not for a window from 1 to 2. Then the pass fails, and Black's moves lose.
    const Corridor d = searchCorridor(9, 0, [](Table& table, const Corridor& k) {
        plant(table, k.passed, 1, 0, 100, Move{}, Bound::Lower);
    });
    CAPTURE(d.value());
    CHECK(d.value().find("at least 900, ") != std::string::npos);
}

TEST_CASE("null move: the position after a pass is one half-move further") {
    // As in "never twice in a row", but first c1d1 c8b8 is searched, and there White plays real moves. If the pass
    // were counted as two half-moves, White would take the last of those for Black's last move, and pass too.
    const Corridor c = searchCorridor(9, 0, [](Table& table, const Corridor& k) {
        plant(table, k.passed, 0, 60, 0);
        plant(table, k.parent, 0, 0, 0, makeMove(2, 3));
        plant(table, corridor(3, 2, Black), 0, -1, 0, makeMove(58, 57));
        plant(table, corridor(3, 1, White), 0, 0, 0);
    });
    CAPTURE(c.value());
    CHECK(c.value().find("at most -900, ") != std::string::npos);
}

TEST_CASE("internal reduction: from depth 4, without a best move, not in check, and not if a mate is near") {
    for (const int beta : {51, 90, Infinite}) {  // off the main line, on it, and with no upper end
        CAPTURE(beta);
        CHECK(!bestUnknown(3, Move{}, false, 50, beta));
        for (const int depth : {4, 5, 40}) {
            CAPTURE(depth);
            CHECK(bestUnknown(depth, Move{}, false, 50, beta));
            CHECK(!bestUnknown(depth, D1e1, false, 50, beta));
            CHECK(!bestUnknown(depth, Move{}, true, 50, beta));
        }
    }
    CHECK(bestUnknown(4, Move{}, false, -(MateBound - 1), MateBound - 1));
    CHECK(!bestUnknown(4, Move{}, false, -(MateBound - 1), MateBound));
    CHECK(!bestUnknown(4, Move{}, false, -MateBound, MateBound - 1));
    CHECK(!bestUnknown(4, Move{}, false, -Infinite, Infinite));
}

TEST_CASE("internal reduction: off the main line, a node whose entry has no move gets one less") {
    // A pass is not tried, as the node is behind. Table shows the depth that was really searched.
    auto depthOf = [](int depth, Move known, Features features) {
        const Corridor c = searchCorridor(depth, -1, [&](Table& table, const Corridor& k) {
            plant(table, k.node, -900, -1, 0, known, Bound::Upper);
        }, features);
        return c.engine->table.probe(c.node.key(), 0)->depth;
    };
    for (int depth = 1; depth <= 9; ++depth) {
        CAPTURE(depth);
        CHECK(depthOf(depth, Move{}, {}) == (depth >= 4 ? depth - 1 : depth));
        CHECK(depthOf(depth, makeMove(58, 57), {}) == depth);
        CHECK(depthOf(depth, Move{}, TableAndZeroWindow) == depth);
    }
}

// The depth of the root and of the node after the best move, if Table has nothing before the last search, or only an
// entry with the move `known` for that node.
static std::string mainLineDepths(const char* fen, int depth, std::optional<Move> known = {}, Features features = {}) {
    const Position root = fromFen(fen);
    const auto engine = std::make_unique<Engine>(features);
    Limits limits;
    limits.depth = depth;
    const std::atomic<bool> stop = false;
    const Move best = engine->searcher.run(root, {}, limits, stop, [&](const SearchInfo& info) {
        if (info.depth != depth - 1) return;
        engine->table.clear();
        if (known) plantMove(engine->table, after(root, {info.line[0]}), *known);
    }).best;
    const auto depthOf = [&](const Position& pos) { return engine->table.probe(pos.key(), 0)->depth; };
    return std::to_string(depthOf(root)) + " " + std::to_string(depthOf(after(root, {best})));
}

TEST_CASE("internal reduction: on the main line too, but not the root, not in check, and not if a mate is near") {
    const char* const quiet = "7k/8/8/8/8/p1p1p1p1/P1P1P1P1/3K4 w - - 0 1";
    CHECK(mainLineDepths(quiet, 5) == "5 3");
    CHECK(mainLineDepths(quiet, 6) == "6 4");
    CHECK(mainLineDepths(quiet, 6, Move{}) == "6 4");
    CHECK(mainLineDepths(quiet, 6, H8g8) == "6 5");
    CHECK(mainLineDepths(quiet, 6, {}, TableAndZeroWindow) == "6 5");
    CHECK(mainLineDepths("7k/8/8/8/8/8/R7/1R4K1 w - - 0 1", 6) == "6 5");  // mate in 2
    // h1h8 is check and wins the rook. The node after it gets one more for the check, and keeps it.
    CHECK(mainLineDepths("r3k3/8/8/8/8/8/8/1K5R w - - 0 1", 6) == "6 6");
}

TEST_CASE("internal reduction: the tests before the moves see the full depth") {
    // An entry with 3 left does not settle a node with 4 left. The search finds that every move loses 900.
    const Corridor hit = searchCorridor(4, -1, [](Table& table, const Corridor& k) {
        plant(table, k.node, 900, -1, 3);
    });
    CHECK(hit.value().find("at least 900, ") != std::string::npos);
    // With 4 left, 80 * 3 is far ahead, as Black is improving. The pass fails, so the moves are searched.
    for (const int eval : {80 * 3 - 1, 80 * 3}) {
        CAPTURE(eval);
        const Corridor c = searchCorridor(4, eval, [](Table&, const Corridor&) {});
        CHECK((c.value().find("at least 900, ") != std::string::npos) == (eval < 80 * 3));
    }
}

// Did row 8 end this node of the corridor at the last depth? Then Table still has what was planted, with no depth.
static bool endedEarly(const Corridor& c, const Position& pos) {
    return c.engine->table.probe(pos.key(), 0)->depth == 0;
}

TEST_CASE("improving: reverse futility uses our evaluation from two half-moves before") {
    // `node` has 3 left, and beta is 0. So it needs 160 if Black is improving since d1c1, and 240 if not. If it is not
    // cut, a pass is tried and fails.
    auto cut = [](int before, int eval) {
        const Corridor c = searchCorridor(3, eval, [&](Table& table, const Corridor&) {
            plant(table, corridor(2, 3, Black), 0, before, 0, makeMove(59, 58));
        });
        CHECK((c.value().find("at least 900, ") != std::string::npos) != endedEarly(c, c.node));
        return endedEarly(c, c.node);
    };
    CHECK(cut(159, 160));   // it was worse
    CHECK(!cut(160, 160));  // it was equal
    CHECK(!cut(161, 160));  // it was better
    CHECK(!cut(100, 159));
    CHECK(!cut(300, 239));
    CHECK(cut(300, 240));
}

TEST_CASE("improving: the first two half-moves have no evaluation before") {
    // After d1c1, Black has 3 left and beta is 0.
    for (const int eval : {159, 160}) {
        CAPTURE(eval);
        const Position first = corridor(2, 3, Black);
        const Corridor c = searchCorridor(1, -1, [&](Table& table, const Corridor&) {
            plant(table, first, 0, eval, 0, makeMove(59, 58));
        });
        CHECK(endedEarly(c, first) == (eval == 160));
    }
    // After d8c8, White has 3 left and beta is 1. The one before is that of the root.
    for (const int before : {160, 161}) {
        CAPTURE(before);
        const Corridor c = searchCorridor(2, -1, [&](Table& table, const Corridor& k) {
            plant(table, corridor(3, 3, White), 0, before, 0, D1e1);
            plant(table, k.parent, 0, 161, 0, C1b1);
        });
        CHECK(endedEarly(c, c.parent) == (before == 160));
    }
}

TEST_CASE("improving: after a pass, our evaluation from before it is used") {
    // `node` has 8 left. After the pass White has 2, and after b1a1 Black has 1 and an evaluation of 50. That is enough
    // if it was less before the pass. Then the pass gives 50. If not, all of Black's moves lose. Before that, c1d1 is
    // searched, where Black's evaluation is 5000, and c8b8 wins.
    for (const int before : {49, 50}) {
        CAPTURE(before);
        const Corridor c = searchCorridor(8, before, [](Table& table, const Corridor& k) {
            plant(table, k.parent, 0, 0, 0, makeMove(2, 3));
            plant(table, corridor(3, 2, Black), 0, 5000, 0, makeMove(58, 57));
            plant(table, corridor(3, 1, White), -900, 0, 100);
            plant(table, k.passed, 0, -1, 0, makeMove(1, 0));
            plant(table, corridor(0, 2, Black), 0, 50, 0);
        });
        CAPTURE(c.value());
        CHECK(c.value().find(before == 49 ? "at most -50, " : "at least 900, ") != std::string::npos);
    }
}

TEST_CASE("late move reduction: not in check, and not if a mate is near") {
    CHECK(allowsReduction(false, 50, 51, 40));
    CHECK(allowsReduction(false, 50, 500, 50));
    CHECK(allowsReduction(false, 50, Infinite, 50));  // an open window is not a mate
    CHECK(!allowsReduction(true, 50, 51, 40));
    for (const int mate : {MateBound, Mate - 1, -MateBound, -(Mate - 2)}) {
        CAPTURE(mate);
        CHECK(!allowsReduction(false, mate, 31500, 40));
        CHECK(!allowsReduction(false, 50, mate, 40));
        CHECK(!allowsReduction(false, 50, 51, mate));
    }
    CHECK(allowsReduction(false, -(MateBound - 1), MateBound - 1, -(MateBound - 1)));
}

TEST_CASE("late move reduction: the depth after a quiet move") {
    auto depths = [](int moveNumber, bool mainLine = false, bool killer = false, int history = 0) {
        std::string found;
        for (const int depth : {3, 6, 10, 20})
            found += std::to_string(depthAfterQuiet(depth, moveNumber, mainLine, killer, history)) + " ";
        return found;
    };
    CHECK(depths(1) == "2 5 9 19 ");
    CHECK(depths(3) == "2 5 9 19 ");
    CHECK(depths(4) == "1 4 7 17 ");    // 1.46, 1.88, 2.19 and 2.61 less
    CHECK(depths(10) == "1 3 6 16 ");   // 1.90, 2.59, 3.11 and 3.80 less
    CHECK(depths(40) == "1 2 5 14 ");   // 2.56, 3.67, 4.49 and 5.60 less
    CHECK(depths(10, true) == "2 4 7 17 ");
    CHECK(depths(10, false, true) == "2 4 7 17 ");
    CHECK(depths(10, true, true) == "2 5 8 18 ");
    CHECK(depths(10, false, false, 8191) == "1 3 6 16 ");
    CHECK(depths(10, false, false, 8192) == "2 4 7 17 ");
    CHECK(depths(10, false, false, 16384) == "2 5 8 18 ");
    CHECK(depths(10, false, false, -8191) == "1 3 6 16 ");
    CHECK(depths(10, false, false, -8192) == "1 2 5 15 ");
    CHECK(depths(10, false, false, -16384) == "1 1 4 14 ");
    for (const int moveNumber : {4, 40, 255}) CHECK(depthAfterQuiet(2, moveNumber, false, false, 0) == 1);
}

TEST_CASE("late move reduction: the depth after a quiet move is always from 1 to depth - 1") {
    int wrong = 0;
    for (int depth = 2; depth < MaxPly; ++depth)
        for (int moveNumber = 1; moveNumber < 256; ++moveNumber)
            for (const bool mainLine : {false, true})
                for (const bool killer : {false, true})
                    for (const int history : {-16384, -8192, 0, 8192, 16384}) {
                        const int next = depthAfterQuiet(depth, moveNumber, mainLine, killer, history);
                        wrong += next < 1 || next > depth - 1;
                    }
    CHECK(wrong == 0);
    CHECK(depthAfterQuiet(1, 200, false, false, 0) == 0);
}

TEST_CASE("late move reduction: rounding cannot differ from one computer to another") {
    // Logarithms can differ in the last digits. No value is so close to a whole number that this matters.
    double closest = 1;
    for (int depth = 1; depth < MaxPly; ++depth)
        for (int moveNumber = 1; moveNumber < 256; ++moveNumber) {
            const double value = reduction(depth, moveNumber);
            closest = std::min(closest, std::abs(value - std::round(value)));
        }
    CHECK(closest > 1e-9);
}

// Like the corridor, but Black also has a rook and a knight. f5d4, f5h4 and f5h6 win a piece, h8h7 loses the rook.
static Position workshop(int whiteFile, int blackFile, Color toMove) {
    std::string top = ".......r", bottom = "........";
    top[blackFile] = 'k';
    bottom[whiteFile] = 'K';
    for (std::string* rank : {&top, &bottom})
        for (char& c : *rank)
            if (c == '.') c = '1';
    return fromFen(top + "/p1p1p1pB/P1P1P1PN/5n2/3N3B/p1p1p1p1/P1P1P1P1/" + bottom +
                   (toMove == White ? " w - - 0 1" : " b - - 0 1"));
}

struct Workshop {
    int rootDepth = 0;
    bool mainLine = false;    // look at Black's moves after d1e1, on the main line, and not at those after c1b1
    int lastScore = 0;        // 24: what the root gets one depth earlier, from d1e1 d8e8 e1f1 e8f8. Needs rootDepth 5
    bool killer = false;      // h8f8 has just ended the sibling node after c1d1
    int score = 5000;         // what White gets after every move of Black
    int before = -2;          // Black's evaluation after d1c1. With -1 after c1b1, Black is improving
    int eval = -1;            // of the node after c1b1, for Black, where alpha is -1
    bool noMove = false;      // Table has no move for that node, which costs it one half-move from depth 4 on
    std::string better = "";  // but at the last depth Table says that this one wins for Black, if this is enough:
    int betterDepth = 0;
    int betterScore = 5000;  // what it wins
    Features features = {};
    int continuation = 0;  // the continuation history of every move after every move, before the search
};

// How much less depth than usual each of Black's moves gets, or "-" if Table never settles it. Every position after
// them is in Table with an entry of depth `known`, which settles the search if that is enough. If not, the search
// replaces it. So the first `known` that is enough is the depth that was asked for. As in the corridor, Table settles
// everything else. Then the depth and score of the node, and whether the answers to the `better` move were searched.
static std::string reductions(const Workshop& w) {
    const Position root = workshop(3, 3, White), parent = workshop(2, 2, White), sibling = workshop(3, 2, Black);
    const Position node = w.mainLine ? workshop(4, 3, Black) : workshop(1, 2, Black);
    const Move h8f8 = makeMove(63, 61), d8e8 = makeMove(59, 60);

    struct Planted {
        Position pos;
        int score, eval, depth;
        Move m;
    };
    std::vector<Planted> planted;
    std::set<std::uint64_t> keys;
    auto add = [&](const Position& pos, int score, int eval, int depth, Move m = {}) {
        if (keys.insert(pos.key()).second) planted.push_back({pos, score, eval, depth, m});  // the first one counts
    };
    // The main line: d1e1 d8e8 e1d1 e8d8, a repetition
    add(root, 0, -2, 0, D1e1);  // White is improving after d1c1 d8c8 too, so c1b1 is not late
    add(workshop(4, 3, Black), 0, 0, 0, d8e8);
    add(workshop(4, 4, White), 0, 0, 0, makeMove(4, 3));
    add(workshop(3, 4, Black), 0, 0, 0, makeMove(60, 59));
    if (w.lastScore != 0) {
        add(workshop(5, 4, Black), 0, 0, 0, makeMove(60, 61));
        add(workshop(5, 5, White), w.lastScore, w.lastScore, 0);
    }
    // d1c1 d8c8, and then c1b1 leads to the other node. d8e8 always refutes d1c1.
    add(workshop(2, 3, Black), 0, w.before, 0, makeMove(59, 58));
    add(workshop(2, 4, White), -5000, 0, 100);
    add(parent, 0, -1, 0, w.killer ? makeMove(2, 3) : makeMove(2, 1));
    add(node, -5000, w.eval, 0, w.noMove ? Move{} : makeMove(58, 57));
    if (w.killer) {
        add(sibling, 0, -1, 0, h8f8);
        add(after(sibling, {h8f8}), -5000, 0, 100);
    }
    MoveList moves;
    generateLegal(node, moves);
    std::vector<Position> next, answered;  // after each move of Black, and after the answers to `better`
    for (int i = 0; i < moves.size; ++i) {
        next.push_back(after(node, {moves.moves[i]}));
        if (w.mainLine && moves.moves[i] == d8e8) continue;
        add(next.back(), w.score, -5000, -1);  // -1: `known`
        MoveList answers;
        generateLegal(next.back(), answers);
        for (int j = 0; j < answers.size; ++j) {
            const Position pos = after(next.back(), {answers.moves[j]});
            const bool isBetter = toText(moves.moves[i]) == w.better;
            add(pos, -w.score, 5000, isBetter ? 10 : 100);  // no more than needed, so that a search would replace it
            if (isBetter) answered.push_back(pos);
        }
    }
    for (int white = 0; white < 8; ++white)
        for (int black = 0; black < 6; ++black)
            for (const Color toMove : {White, Black}) {
                const Position pos = workshop(white, black, toMove);
                add(pos, 5000, 5000, 100);
                MoveList others;
                generateLegal(pos, others);
                for (int i = 0; i < others.size; ++i) add(after(pos, {others.moves[i]}), 5000, 5000, 100);
            }

    std::vector<int> asked(next.size(), -1);
    std::string end;
    int nodeDepth = 0;
    for (int known = 0; known < w.rootDepth; ++known) {
        const auto engine = std::make_unique<Engine>(w.features);
        for (auto& to : Inside::continuation(engine->searcher))
            for (auto& followUps : to)
                for (auto& piece : followUps) std::fill_n(piece, 64, std::int16_t(w.continuation));
        Table& table = engine->table;
        auto textsOf = [&](const std::vector<Position>& positions) {
            std::vector<std::string> texts;
            for (const Position& pos : positions) texts.push_back(text(table.probe(pos.key(), 0)));
            return texts;
        };
        std::vector<std::string> before, answersBefore;
        auto plantAll = [&](bool last) {
            table.clear();
            for (const Planted& p : planted) plant(table, p.pos, p.score, p.eval, p.depth < 0 ? known : p.depth, p.m);
            for (int i = 0; last && i < moves.size; ++i)
                if (toText(moves.moves[i]) == w.better)
                    plant(table, next[std::size_t(i)], -w.betterScore, -5000, w.betterDepth);
            before = textsOf(next);
            answersBefore = textsOf(answered);
        };
        plantAll(false);
        Limits limits;
        limits.depth = w.rootDepth;
        const std::atomic<bool> stop = false;
        const SearchResult result = engine->searcher.run(root, {}, limits, stop, [&](const SearchInfo& info) {
            if (info.depth < w.rootDepth) plantAll(info.depth == w.rootDepth - 1);
            if (info.depth == w.rootDepth - 1) CHECK(info.score == w.lastScore);
        });
        CHECK(toText(result.best) == "d1e1");
        CHECK(result.score == 0);
        const std::vector<std::string> now = textsOf(next);
        for (std::size_t i = 0; i < next.size(); ++i)
            if (asked[i] < 0 && now[i] == before[i]) asked[i] = known;
        const TableHit hit = table.probe(node.key(), 0).value();
        nodeDepth = hit.depth;
        end = "of " + std::to_string(hit.depth) + ", " + std::to_string(hit.score);
        if (textsOf(answered) != answersBefore) end += ", answers searched";
    }
    std::string found;
    for (const int depth : asked) found += (depth < 0 ? "-" : std::to_string(nodeDepth - 1 - depth)) + " ";
    return found + end;
}

TEST_CASE("late move reduction: which moves of a node get less depth, and how much") {
    // Black's moves: g7h6, f5d4, f5h4, f5h6, h8h7 (all captures), f5d6, h8d8, h8e8, h8f8, h8g8, c8b8, c8d8.
    // Tried in this order: c8b8 from Table, 4 good captures, c8d8 which has some history, h8g8, the other rook and
    // knight moves, and h8h7. h8g8 is skipped with little depth left, because it loses the rook, so its history got
    // less bad. With 9 left, the sixth move gets 0.8 + ln 9 * ln 6 / 2.3 = 2.51 less, and the eleventh 3.09.
    CHECK(reductions({.rootDepth = 14}) == "0 0 0 0 0 2 2 2 3 2 0 2 of 9, -5000");
    CHECK(reductions({.rootDepth = 15}) == "0 0 0 0 0 2 2 3 3 2 0 2 of 10, -5000");
    // Continuation history does not count. If it did, 8192 after the halving would give one less for all.
    CHECK(reductions({.rootDepth = 14, .continuation = 16384}) == reductions({.rootDepth = 14}));
    // As a killer, h8f8 is the sixth move, and gets one less.
    CHECK(reductions({.rootDepth = 12, .killer = true}) == "0 0 0 0 0 2 2 2 1 2 0 2 of 8, -5000");
    // It ends the sibling node at every depth. In a longer search its history gets above 8192, for one less again.
    CHECK(reductions({.rootDepth = 17, .killer = true}) == "0 0 0 0 0 3 2 3 0 3 0 3 of 13, -5000");
    // On the main line it is one less for all. The moves are the same, but for d8c8, a killer, and d8e8 at the end.
    CHECK(reductions({.rootDepth = 12, .mainLine = true}) == "0 0 0 0 0 1 2 2 1 0 - of 11, 0");
    // The window at the root is from -1 to 49, so d8e8 raises Black's alpha to beta - 1. It is still the main line.
    CHECK(reductions({.rootDepth = 5, .mainLine = true, .lastScore = 24}) == "0 0 0 0 0 0 1 1 1 0 - of 4, 0");
    CHECK(reductions({.rootDepth = 12, .score = Mate - 20}) == "0 0 0 0 0 0 0 0 0 0 0 0 of 7, -30979");
    CHECK(reductions({.rootDepth = 12, .features = TableAndZeroWindow}) == "0 0 0 0 0 0 0 0 0 0 0 0 of 9, -5000");
}

TEST_CASE("late move reduction: every way out of check gets the same depth") {
    // Six king moves, all quiet. The extension makes up for the half-move.
    const Position root = fromFen("8/5k1p/p7/8/P3K3/8/4r2P/8 w - - 1 16");
    const auto engine = std::make_unique<Engine>(Features{});
    searchTo(*engine, 5, root);
    MoveList moves;
    generateLegal(root, moves);
    REQUIRE(moves.size == 6);
    for (int i = 0; i < moves.size; ++i) {
        CAPTURE(toText(moves.moves[i]));
        const auto hit = engine->table.probe(after(root, {moves.moves[i]}).key(), 1);
        REQUIRE(hit.has_value());
        CHECK(hit->depth == 5);
    }
}

TEST_CASE("late move reduction: a move that is better with less depth is searched with all of it") {
    // Then it is as bad as the others. On the main line, that is known before the window is opened for it.
    CHECK(reductions({.rootDepth = 12, .better = "h8g8", .betterDepth = 4}) == "0 0 0 0 0 2 2 2 2 - 0 2 of 7, -5000");
    CHECK(reductions({.rootDepth = 12, .mainLine = true, .better = "h8g8", .betterDepth = 8}) ==
          "0 0 0 0 0 1 2 2 - 0 - of 11, 0");
    // Black already has -1. A move that only gets the same is not better, so what Table has for h8g8 is always enough.
    CHECK(reductions({.rootDepth = 12, .better = "h8g8", .betterDepth = 4, .betterScore = -1}) ==
          "0 0 0 0 0 2 2 2 2 6 0 2 of 7, -1");
}

TEST_CASE("late move pruning: after 4 + depth * depth quiet moves, or half if not improving, up to depth 5") {
    const int searched[2][5] = {{2, 4, 6, 10, 14}, {5, 8, 13, 20, 29}};  // not improving, improving, at depth 1 to 5
    for (const bool improving : {false, true}) {
        CAPTURE(improving);
        for (int depth = 1; depth <= 5; ++depth) {
            CAPTURE(depth);
            const int most = searched[improving][depth - 1];
            CHECK(!tooLate(depth, most - 1, 40, improving));
            CHECK(tooLate(depth, most, 40, improving));
            CHECK(tooLate(depth, most + 1, 40, improving));
            CHECK(!tooLate(depth, 200, -Infinite, improving));  // nothing was searched yet
            CHECK(!tooLate(depth, 200, -MateBound, improving));  // a mate is near
            CHECK(tooLate(depth, 200, -(MateBound - 1), improving));
        }
        CHECK(!tooLate(6, 200, 40, improving));
    }
}

// Which of Black's moves are skipped, in the order they are tried. Each move is made the only good one in turn. If the
// node does not find it, it was skipped. Black has 7 quiet moves. h8g8 loses the rook, and h8h7 is a capture that wins
// a bishop for it. Exchange pruning skips h8g8 with up to 6 left, and h8h7 with up to 3.
static std::string skipped(Workshop w) {
    std::string found;
    for (const char* move : {"c8b8", "g7h6", "f5d4", "f5h4", "f5h6", "c8d8", "f5d6", "h8d8", "h8e8", "h8f8", "h8g8",
                             "h8h7"}) {
        w.better = move;
        w.betterDepth = 100;
        if (reductions(w).find(", 5000") == std::string::npos) found += std::string(move) + " ";
    }
    return found;
}

TEST_CASE("internal reduction: the moves see the reduced depth") {
    // The node has 4 left, and so 3. The four good captures come first now, so c8b8 can be skipped too.
    CHECK(skipped({.rootDepth = 9, .noMove = true}) == "h8g8 h8h7 ");  // h8h7 is skipped with up to 3
    CHECK(skipped({.rootDepth = 9, .eval = -1 - 120 - 3 * 90, .noMove = true}) ==
          "c8b8 c8d8 f5d6 h8d8 h8e8 h8f8 h8g8 h8h7 ");
    // It has 9 left, and so 8. The quiet moves are number 5 to 11, and get from 2.25 to 2.97 less.
    CHECK(reductions({.rootDepth = 14, .noMove = true}) == "0 0 0 0 0 2 2 2 2 2 2 2 of 8, -5000");
}

TEST_CASE("late move pruning: which moves of a node are skipped") {
    // With 1 left, 5 quiet moves are searched, so not h8f8.
    CHECK(skipped({.rootDepth = 5}) == "h8f8 h8g8 h8h7 ");
    CHECK(skipped({.rootDepth = 6}) == "h8g8 h8h7 ");  // 2 left, enough for 8
    CHECK(skipped({.rootDepth = 5, .score = Mate - 20}) == "");
    CHECK(skipped({.rootDepth = 4, .features = TableAndZeroWindow}) == "");
}

TEST_CASE("improving: late move pruning skips more if our evaluation did not go up") {
    // With 1 left, 2 quiet moves are searched and not 5: c8b8 and h8d8. With 2 left, 4 and not 8: c8d8 and f5d6 too.
    // Black's evaluation is -1. h8g8 and h8h7 lose too much.
    for (const int before : {-1, 0}) {
        CAPTURE(before);
        CHECK(skipped({.rootDepth = 5, .before = before}) == "c8d8 f5d6 h8e8 h8f8 h8g8 h8h7 ");
        CHECK(skipped({.rootDepth = 6, .before = before}) == "h8e8 h8f8 h8g8 h8h7 ");
    }
}

TEST_CASE("futility: far behind means 120, and 90 for each depth left, up to depth 6, and not if a mate is near") {
    for (const int alpha : {-300, 0, 51})
        for (int depth = 1; depth <= 6; ++depth) {
            CAPTURE(alpha);
            CAPTURE(depth);
            const int limit = alpha - 120 - 90 * depth;
            CHECK(tooFarBehind(depth, limit - 1, alpha, alpha - 1));
            CHECK(tooFarBehind(depth, limit, alpha, alpha - 1));
            CHECK(!tooFarBehind(depth, limit + 1, alpha, alpha - 1));
            CHECK(!tooFarBehind(depth, limit, alpha, -Infinite));  // nothing was searched yet
            CHECK(!tooFarBehind(depth, limit, alpha, -MateBound));
            CHECK(tooFarBehind(depth, limit, alpha, -(MateBound - 1)));
        }
    CHECK(!tooFarBehind(7, -5000, 0, -100));
}

TEST_CASE("futility: which moves of a node are skipped") {
    // alpha is -1. c8b8 is quiet too, but it is the first move. At the limits, Black is improving by 1.
    const std::string allQuiet = "c8d8 f5d6 h8d8 h8e8 h8f8 h8g8 h8h7 ";  // and h8h7, for losing too much
    CHECK(skipped({.rootDepth = 6, .eval = -1 - 120 - 2 * 90}) == allQuiet);
    CHECK(skipped({.rootDepth = 6, .before = -301, .eval = -1 - 120 - 2 * 90 + 1}) == "h8g8 h8h7 ");
    // Skipped moves do not count for late move pruning, and those that it skips stay skipped.
    CHECK(skipped({.rootDepth = 5, .eval = -1 - 120 - 90}) == allQuiet);
    CHECK(skipped({.rootDepth = 5, .before = -211, .eval = -1 - 120 - 90 + 1}) == "h8f8 h8g8 h8h7 ");
    // With 4 left, h8h7 does not lose too much. It comes after the skipped moves, and is still searched.
    CHECK(skipped({.rootDepth = 9, .eval = -1 - 120 - 4 * 90}) == "c8d8 f5d6 h8d8 h8e8 h8f8 h8g8 ");
    CHECK(skipped({.rootDepth = 6, .killer = true, .eval = -2000}) == allQuiet);  // h8f8 is a killer
    CHECK(skipped({.rootDepth = 6, .score = Mate - 20, .eval = -2000}) == "");
    CHECK(skipped({.rootDepth = 5, .eval = -2000, .features = TableAndZeroWindow}) == "");
}

// Are all moves of this node searched? Then Table has every position after them.
static bool allSearched(Table& table, const Position& pos) {
    MoveList moves;
    generateLegal(pos, moves);
    for (int i = 0; i < moves.size; ++i)
        if (!table.probe(after(pos, {moves.moves[i]}).key(), 0)) return false;
    return true;
}

TEST_CASE("late move pruning, futility and exchange pruning: not on the main line") {
    // In the second position, e4d5 wins the queen, and White is far behind before it. The window has no mate scores.
    for (const Position& root : {Position::start(), fromFen("4k3/8/8/3q4/4P3/8/8/4K3 w - - 0 1")}) {
        CAPTURE(root.toFen());
        const auto engine = std::make_unique<Engine>(Features{});
        Inside::prepare(engine->searcher, 5);
        const int score = Inside::search(engine->searcher, root, 1, -500, 500, 1);
        CHECK(std::abs(score) < 500);
        CHECK(allSearched(engine->table, root));
    }
}

TEST_CASE("exchange pruning: more depth allows a bigger loss, and captures may lose more than quiet moves") {
    const int quiet[] = {-50, -100, -150, -200, -250, -300}, noisy[] = {-20, -80, -180, -320, -500, -720};
    for (int depth = 1; depth <= 6; ++depth) {
        CAPTURE(depth);
        CHECK(exchangeLimit(depth, true) == quiet[depth - 1]);
        CHECK(exchangeLimit(depth, false) == noisy[depth - 1]);
    }
}

TEST_CASE("exchange pruning: which moves are skipped at which depth") {
    // The exchange values are worked out by hand. They are always whole hundreds.
    const struct { const char* fen; std::string move; bool quiet; int value, skippedTo; } cases[] = {
        {"7k/8/3p4/8/4P3/8/8/K7 w - - 0 1", "e4e5", true, -100, 1},      // exactly the limit at depth 2
        {"7k/8/3p4/8/3P4/5N2/8/K7 w - - 0 1", "f3e5", true, -200, 3},    // exactly the limit at depth 4
        {"7k/8/3p4/8/8/5N2/8/K7 w - - 0 1", "f3e5", true, -300, 5},      // exactly the limit at depth 6
        {"7k/8/3p4/8/8/8/8/K3R3 w - - 0 1", "e1e5", true, -500, 6},
        {"7k/8/3p4/8/8/8/8/K3R3 w - - 0 1", "e1e4", true, 0, 0},
        {"7r/1P6/8/8/8/8/8/K6k w - - 0 1", "b7b8q", false, -100, 2},
        {"7k/8/3p4/4p3/8/5N2/8/K7 w - - 0 1", "f3e5", false, -200, 3},
        {"7k/8/3p4/4p3/8/8/8/K3R3 w - - 0 1", "e1e5", false, -400, 4},
        {"7k/8/3b4/4p3/8/5N2/8/K3Q3 w - - 0 1", "e1e5", false, -500, 4},  // exactly the limit at depth 5
        {"7k/8/3p4/4n3/8/8/8/K3Q3 w - - 0 1", "e1e5", false, -600, 5},
        {"7k/8/3p4/4p3/8/8/8/K3Q3 w - - 0 1", "e1e5", false, -800, 6},
        {"7k/8/2p5/3p4/4P3/8/8/K7 w - - 0 1", "e4d5", false, 0, 0},
    };
    for (const auto& [fen, move, quiet, value, skippedTo] : cases) {
        const Position pos = fromFen(fen);
        CAPTURE(fen);
        CAPTURE(move);
        MoveList moves;
        generateLegal(pos, moves);
        const Move m = *std::find_if(moves.moves, moves.moves + moves.size,
                                     [&](Move other) { return toText(other) == move; });
        REQUIRE(toText(m) == move);
        REQUIRE(isNoisy(pos, m) != quiet);
        REQUIRE(seeAtLeast(pos, m, value));
        REQUIRE(!seeAtLeast(pos, m, value + 1));
        for (int depth = 1; depth <= 8; ++depth) {
            CAPTURE(depth);
            CHECK(losesTooMuch(pos, m, quiet, depth, 40) == (depth <= skippedTo));
            CHECK(losesTooMuch(pos, m, quiet, depth, -(MateBound - 1)) == (depth <= skippedTo));
            CHECK(!losesTooMuch(pos, m, quiet, depth, -Infinite));  // nothing was searched yet
            CHECK(!losesTooMuch(pos, m, quiet, depth, -MateBound));
        }
    }
}

TEST_CASE("exchange pruning: any move that is generated can be tested, and legal king moves are never skipped") {
    int castlings = 0, enPassants = 0, promotions = 0, illegal = 0;
    playRandomGames([&](const Position& pos, Move, const Position&) {
        MoveList moves;
        generate(pos, Gen::All, moves);
        for (int i = 0; i < moves.size; ++i) {
            const Move m = moves.moves[i];
            const bool tooMuch = losesTooMuch(pos, m, !isNoisy(pos, m), 1, 0);
            castlings += m.kind() == Castling;
            enPassants += m.kind() == EnPassant;
            promotions += m.kind() == Promotion;
            const bool legal = Position(pos).play(m);
            illegal += !legal;
            if (legal && tooMuch && typeOf(pos.pieceOn(m.from())) == King)
                FAIL_CHECK(pos.toFen(), " ", toText(m), " is skipped");
        }
    });
    for (const int seen : {castlings, enPassants, promotions, illegal}) CHECK(seen > 10);
}

TEST_CASE("exchange pruning: which moves of a node are skipped") {
    // h8g8 is quiet and loses 500, h8h7 is a capture and loses 200. All others are safe.
    CHECK(skipped({.rootDepth = 8}) == "h8g8 h8h7 ");  // 3 left
    CHECK(skipped({.rootDepth = 9}) == "h8g8 ");       // 4 left
    CHECK(skipped({.rootDepth = 11}) == "h8g8 ");      // 6 left
    CHECK(skipped({.rootDepth = 12}) == "");           // 7 left
    // A skipped move has no number, and does not change the score. h8g8 shows 3 because nothing touched its entry.
    CHECK(reductions({.rootDepth = 9}) == "0 0 0 0 0 2 1 2 2 3 0 1 of 4, -5000");
    CHECK(skipped({.rootDepth = 6, .score = Mate - 20}) == "");
    CHECK(skipped({.rootDepth = 5, .features = TableAndZeroWindow}) == "");
}

TEST_CASE("exchange pruning: killers too") {
    // e1e5 loses the rook for nothing. It is tried second, after the move from Table.
    const Position pos = fromFen("7k/8/3p4/8/8/8/8/K3R3 w - - 0 1");
    const Move a1b1 = makeMove(0, 1), e1e5 = makeMove(4, 36);
    for (const Features features : {TableAndZeroWindow, Features{}}) {
        const auto engine = std::make_unique<Engine>(features);
        plant(engine->table, pos, 0, evaluate(pos), 0, a1b1);
        Inside::prepare(engine->searcher, 5);
        Inside::frame(engine->searcher, 1).killers[0] = e1e5;
        const int alpha = evaluate(pos) + 100;  // no move reaches this, but it is close enough for futility
        CHECK(Inside::search(engine->searcher, pos, 1, alpha, alpha + 1, 1) <= alpha);
        CHECK(engine->table.probe(after(pos, {e1e5}).key(), 0).has_value() == !features.shortcuts);
    }
}

TEST_CASE("exchange pruning: not on the main line") {
    // Black has 4 left, and the root's window is from -25 to 25. h8g8 loses the rook. It is searched with one less.
    CHECK(reductions({.rootDepth = 5, .mainLine = true}) == "0 0 0 0 0 0 1 1 1 0 - of 4, 0");
}

TEST_CASE("late move pruning, futility and exchange pruning: not if alpha and beta are mate scores") {
    // d1d8 is mate. After any other move and any answer, White has 1 left, and looks for a mate that is as fast. No
    // other move comes near, and there are more than 5 quiet ones.
    const Position root = fromFen("6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1");
    const auto engine = std::make_unique<Engine>(Features{});
    Limits limits;
    limits.depth = 3;
    const std::atomic<bool> stop = false;
    engine->searcher.run(root, {}, limits, stop, [&](const SearchInfo& info) {
        CHECK(info.score == Mate - 1);
        if (info.depth == 2) engine->table.clear();
    });
    int nodes = 0;
    MoveList moves;
    generateLegal(root, moves);
    for (int i = 0; i < moves.size; ++i) {
        const Position other = after(root, {moves.moves[i]});
        MoveList answers;
        generateLegal(other, answers);
        for (int j = 0; j < answers.size; ++j) {
            const Position node = after(other, {answers.moves[j]});
            const auto hit = engine->table.probe(node.key(), 0);
            if (!hit || hit->depth != 1) continue;
            CAPTURE(node.toFen());
            CHECK(allSearched(engine->table, node));
            ++nodes;
        }
    }
    CHECK(nodes >= 10);
}

// The kings step sideways and back: g1h1 g8h8 h1g1 h8g8, a repetition, is the main line and scores 0. The other line is
// `first`, `reply` and `second`, to a node where every move of Black loses 5000, but only a search can tell. Table
// settles all other moves. They are bad for the side that plays them, but after `first` another reply is good.
struct OpenLine {
    int rootDepth;
    Move first, reply, second;
    int before = -1, eval = -1;  // Black's evaluation after `first`, and in the node
    Position root = fromFen("6k1/4b1pp/5n2/1q6/8/1brr4/8/R5K1 w - - 0 1");
    Position afterFirst = after(root, {first}), parent = after(afterFirst, {reply}), node = after(parent, {second});
};
constexpr Move G1f1 = makeMove(6, 5), G8h8 = makeMove(62, 63), A1a8 = makeMove(0, 56);

static std::vector<Position> childrenOf(const Position& pos) {
    MoveList moves;
    generateLegal(pos, moves);
    std::vector<Position> children;
    for (int i = 0; i < moves.size; ++i) children.push_back(after(pos, {moves.moves[i]}));
    return children;
}

static std::unique_ptr<Engine> searchLine(const OpenLine& w, const std::function<void(Table&)>& more = {}) {
    REQUIRE(isLegal(w.root, w.first));
    REQUIRE(isLegal(w.afterFirst, w.reply));
    REQUIRE(isLegal(w.parent, w.second));
    auto engine = std::make_unique<Engine>(Features{});
    Table& table = engine->table;
    auto plantAll = [&] {
        table.clear();
        Position pos = w.root;
        std::vector<Position> line;
        for (const Move m : {makeMove(6, 7), G8h8, makeMove(7, 6), makeMove(63, 62)}) {
            line.push_back(pos);
            plant(table, pos, 0, 0, 0, m);
            pos.play(m);
        }
        plant(table, w.afterFirst, 0, w.afterFirst.inCheck() ? NoScore : w.before, 0, w.reply);
        plant(table, w.parent, 0, 0, 0, w.second);
        plant(table, w.node, 0, w.node.inCheck() ? NoScore : w.eval, 0);
        if (more) more(table);
        auto settle = [&](const Position& other, int score) {
            if (!table.probe(other.key(), 0)) plant(table, other, score, score, 100);
        };
        for (const Position& answer : childrenOf(w.node)) {
            plant(table, answer, 5000, -5000, 0);
            for (const Position& other : childrenOf(answer)) settle(other, -5000);
        }
        for (const Position& other : childrenOf(w.afterFirst)) settle(other, -5000);  // refutes `first`
        for (const Position& before : line)
            for (const Position& child : childrenOf(before)) settle(child, 5000);
        for (const Position& child : childrenOf(w.parent)) settle(child, 5000);
    };
    plantAll();
    Limits limits;
    limits.depth = w.rootDepth;
    const std::atomic<bool> stop = false;
    const SearchResult result = engine->searcher.run(w.root, {}, limits, stop, [&](const SearchInfo& info) {
        if (info.depth < w.rootDepth) plantAll();
    });
    CHECK(toText(result.best) == "g1h1");
    CHECK(result.score == 0);
    return engine;
}

TEST_CASE("late move pruning and exchange pruning: not in check") {
    // After g1f1 g8h8, the check a1a8 has 9 answers, all quiet. It leaves Black with 2 half-moves, the extension
    // included. Without a check, only 8 would be searched.
    const OpenLine w{.rootDepth = 5, .first = G1f1, .reply = G8h8, .second = A1a8};  // g1f1 gets one less
    const std::vector<Position> answers = childrenOf(w.node);
    REQUIRE(answers.size() == 9);
    const auto engine = searchLine(w);
    CHECK(engine->table.probe(w.node.key(), 0)->depth == 2);
    for (const Position& answer : answers) {
        CAPTURE(answer.toFen());
        CHECK(engine->table.probe(answer.key(), 0)->depth >= 1);
    }
}

TEST_CASE("improving: after a check there is no evaluation before, whatever other lines had there") {
    // a1a8 is check, and after f6e8 a8a2 Black has 2 left. An evaluation of 80 is enough if Black is improving. After
    // the root moves tried before it, Black's evaluation at that place is 5000, and reverse futility ends the node.
    for (const int eval : {79, 80}) {
        CAPTURE(eval);
        const OpenLine w{.rootDepth = 5, .first = A1a8, .reply = makeMove(45, 60), .second = makeMove(56, 8),
                         .eval = eval};
        REQUIRE(w.afterFirst.inCheck());
        const auto engine = searchLine(w, [&](Table& table) {
            for (const Position& other : childrenOf(w.root))
                if (!table.probe(other.key(), 0)) plant(table, other, 0, 5000, 0);
        });
        const std::string value = text(engine->table.probe(w.parent.key(), 0));
        CAPTURE(value);
        CHECK(value.find(eval == 80 ? "at most -80, " : "at least 5000, ") != std::string::npos);
        CHECK(engine->table.probe(w.parent.key(), 0)->depth == 3);
    }
}

TEST_CASE("late move pruning: the quiet moves of a node with many, and the reduced depth counts") {
    // After g1f1 g8h8 a1b1 Black has 4 left, and 3 after the internal reduction.
    for (const int before : {-2, -1}) {
        const OpenLine w{.rootDepth = 7, .first = G1f1, .reply = G8h8, .second = makeMove(0, 1), .before = before};
        const auto engine = searchLine(w);
        CHECK(engine->table.probe(w.node.key(), 0)->depth == 3);
        MoveList moves;
        generateLegal(w.node, moves);
        int searched = 0;
        for (int i = 0; i < moves.size; ++i) {
            const Position answer = after(w.node, {moves.moves[i]});
            REQUIRE(!childrenOf(answer).empty());
            searched += !isNoisy(w.node, moves.moves[i]) && engine->table.probe(answer.key(), 0)->depth > 0;
        }
        CHECK(searched == (before == -2 ? 13 : 6));
    }
}

TEST_CASE("singular extension: when a Table move may get one") {
    const TableHit good{D1e1, 50, 0, 5, Bound::Lower};
    CHECK(maybeSingular(good, 8, 1, 10));
    CHECK(!maybeSingular(good, 8, 0, 10));
    CHECK(!maybeSingular(good, 7, 1, 10));
    CHECK(maybeSingular(good, 8, 19, 10));  // up to twice the depth of the root, as in check
    CHECK(!maybeSingular(good, 8, 20, 10));
    auto with = [&](auto change, int depth = 8) {
        TableHit hit = good;
        change(hit);
        return maybeSingular(hit, depth, 1, 10);
    };
    CHECK(!with([](TableHit& hit) { hit.move = Move{}; }));
    CHECK(!with([](TableHit& hit) { hit.depth = 4; }));
    CHECK(!with([](TableHit&) {}, 9));
    CHECK(with([](TableHit& hit) { hit.depth = 6; }, 9));
    CHECK(with([](TableHit& hit) { hit.bound = Bound::Exact; }));
    CHECK(!with([](TableHit& hit) { hit.bound = Bound::Upper; }));
    for (const int sign : {1, -1}) {
        CHECK(with([&](TableHit& hit) { hit.score = sign * (MateBound - 1); }));
        CHECK(!with([&](TableHit& hit) { hit.score = sign * MateBound; }));
    }
    CHECK(singularLimit(50, 8) == 34);
    CHECK(singularLimit(-50, 11) == -72);
    CHECK(singularDepth(8) == 3);
    CHECK(singularDepth(9) == 4);
    CHECK(singularDepth(MaxPly - 1) == 63);
}

// A node on its own, searched directly. Table has an entry for it with the move `known`, and settles both the position
// after each move, up to a depth of `depth` - 1, and everything after that. A pass would give 5000. All scores are for
// the side to move.
struct Lone {
    Position pos;
    Move known;
    int alpha, beta;
    int others = 33;               // what the other moves lead to
    int depth = 8;                 // with the extension for check
    int score = 50, hitDepth = 5;  // of the entry. `known` leads to that score, and the others are compared with 34
    Bound bound = Bound::Lower;
    int eval = -1;
    int ply = 1;
    Features features = {};
    int less = 0;  // that much less depth in the entries after each move
    std::uint64_t nodeLimit = std::numeric_limits<std::uint64_t>::max();
};

struct Looked {
    std::unique_ptr<Engine> engine;
    int result;
    bool stored;       // the node, so its moves were searched to the end
    std::string more;  // the moves for which the entry with `depth` - 1 was not enough
};

static Looked look(const Lone& w, Move without = {}, int withoutDepth = 0) {
    Looked found{std::make_unique<Engine>(w.features), 0, false, ""};
    Table& table = found.engine->table;
    Searcher& s = found.engine->searcher;
    Inside::prepare(s, 10, w.nodeLimit);
    Inside::frame(s, w.ply - 1).current = makeMove(8, 16);  // not a pass
    Inside::frame(s, w.ply - 1).piece = makePiece(opposite(w.pos.sideToMove()), Pawn);
    plant(table, w.pos, w.score, w.pos.inCheck() ? NoScore : w.eval, w.hitDepth, w.known, w.bound);
    MoveList moves;
    generateLegal(w.pos, moves);
    REQUIRE((w.known == Move{} || isLegal(w.pos, w.known)));
    const int childDepth = (without == Move{} ? w.depth : withoutDepth) - 1 - w.less;
    for (int i = 0; i < moves.size; ++i) {
        const Position next = after(w.pos, {moves.moves[i]});
        const int score = moves.moves[i] == w.known ? w.score : w.others;
        plant(table, next, -score, next.inCheck() ? NoScore : -5000, childDepth);
        for (const Position& later : childrenOf(next)) plant(table, later, score, 0, 100);
    }
    if (!w.pos.inCheck()) {
        Position passed = w.pos;
        passed.playNull();
        plant(table, passed, -5000, 0, 100);
    }
    const std::string before = text(table.probe(w.pos.key(), 0));
    const bool extended = w.features.shortcuts && w.pos.inCheck();
    found.result = without == Move{}
                       ? Inside::search(s, w.pos, extended ? w.depth - 1 : w.depth, w.alpha, w.beta, w.ply)
                       : Inside::search(s, w.pos, withoutDepth, w.alpha, w.beta, w.ply, without);
    found.stored = text(table.probe(w.pos.key(), 0)) != before;
    for (int i = 0; i < moves.size; ++i) {
        const auto hit = table.probe(after(w.pos, {moves.moves[i]}).key(), 0);
        if (hit->bound != Bound::Exact || hit->depth != childDepth) found.more += toText(moves.moves[i]) + " ";
    }
    return found;
}

// White's king can go to a1 and c1. In the others Black is in check, and the king can go to a7 and b7, or only to a7.
static Position twoMoves() { return corridor(1, 2, White); }
constexpr Move B1a1 = makeMove(1, 0), B1c1 = makeMove(1, 2), A8a7 = makeMove(56, 48);
static const char* const TwoAnswers = "k6R/8/8/8/8/8/8/K7 b - - 0 1",
                 *const OneAnswer = "k6R/8/P7/8/8/8/8/K7 b - - 0 1";

TEST_CASE("a late move that gets exactly beta is not searched again") {
    // Three positions: the node, and the ones after b1a1 and b1c1.
    const Looked found = look({.pos = twoMoves(), .known = B1a1, .alpha = 33, .beta = 34, .others = 34, .score = 20,
                               .features = TableAndZeroWindow});
    CHECK(found.result == 34);
    CHECK(Inside::nodes(found.engine->searcher) == 3);
}

TEST_CASE("internal reduction: the history gets the bonus for the reduced depth") {
    const Looked found = look({.pos = twoMoves(), .known = Move{}, .alpha = 33, .beta = 34, .others = 40});
    CHECK(text(found.engine->table.probe(twoMoves().key(), 0)) == "b1a1, at least 40, eval -1, depth 7");
    CHECK((*Inside::followUps(found.engine->searcher, 1, 1))[makePiece(White, King)][B1a1.to()] == historyBonus(7));
}

TEST_CASE("singular extension: the Table move gets one more if no other comes near it, and only that move") {
    // White's window is from 60 to 61, so both moves are searched.
    const Lone w{.pos = twoMoves(), .known = B1a1, .alpha = 60, .beta = 61};
    CHECK(look(w).more == "b1a1 ");
    CHECK(look(w).result == 50);
    CHECK(look(w).stored);
    auto more = [&](auto change) {
        Lone other = w;
        change(other);
        return look(other).more;
    };
    CHECK(more([](Lone& o) { o.others = 34; }) == "");
    CHECK(more([](Lone& o) { o.bound = Bound::Exact; }) == "b1a1 ");
    CHECK(more([](Lone& o) { o.bound = Bound::Upper; }) == "");
    CHECK(more([](Lone& o) { o.hitDepth = 4; }) == "");
    CHECK(more([](Lone& o) { o.depth = 7; }) == "");
    CHECK(more([](Lone& o) { o.ply = 19; }) == "b1a1 ");
    CHECK(more([](Lone& o) { o.ply = 20; }) == "");
    CHECK(more([](Lone& o) { o.features = TableAndZeroWindow; }) == "");
    // In check too. There the depth includes the extension for it.
    const Lone check{.pos = fromFen(TwoAnswers), .known = A8a7, .alpha = 60, .beta = 61};
    CHECK(look(check).more == "a8a7 ");
}

TEST_CASE("singular extension: an only move always gets it") {
    for (const auto& [pos, known] : {std::pair{corridor(0, 2, White), makeMove(0, 1)}, {fromFen(OneAnswer), A8a7}}) {
        CAPTURE(pos.toFen());
        REQUIRE(childrenOf(pos).size() == 1);
        const Lone w{.pos = pos, .known = known, .alpha = 60, .beta = 61};
        CHECK(look(w).more == toText(known) + " ");
        // Without it the search says that nothing beats alpha, and not that this is mate or stalemate.
        for (const int alpha : {-200, 33, 5000}) {
            Lone other = w;
            other.alpha = alpha;
            other.beta = alpha + 1;
            const Looked found = look(other, known, 3);
            CHECK(found.result == alpha);
            CHECK(!found.stored);
        }
    }
}

TEST_CASE("singular extension: on the main line too") {
    // Table settles nothing on the main line, so both moves are searched there, b1c1 because it turns out to be better.
    // The depths after them are one less than what was asked for, because Table has no move for those positions.
    auto depths = [](int others) {
        const Looked found = look({.pos = twoMoves(), .known = B1a1, .alpha = -100, .beta = 100, .others = others});
        std::string result;
        for (const Move m : {B1a1, B1c1})
            result += std::to_string(found.engine->table.probe(after(twoMoves(), {m}).key(), 0)->depth) + " ";
        return result;
    };
    CHECK(depths(33) == "7 6 ");
    CHECK(depths(34) == "6 6 ");
}

TEST_CASE("singular extension: two good moves end a node, but not on the main line, in check or near a mate") {
    const Lone w{.pos = twoMoves(), .known = B1a1, .alpha = 33, .beta = 34, .others = 34};
    const Looked ended = look(w);
    CHECK(ended.result == 34);
    CHECK(look({.pos = twoMoves(), .known = B1a1, .alpha = 33, .beta = 34, .others = 40}).result == 34);
    CHECK(!ended.stored);
    auto stored = [&](auto change) {
        Lone other = w;
        change(other);
        return look(other).stored;
    };
    CHECK(stored([](Lone& o) { o.others = 33; }));                                  // the Table move is singular
    CHECK(stored([](Lone& o) { o.alpha = 34, o.beta = 35; }));                      // 34 is not enough
    CHECK(stored([](Lone& o) { o.alpha = 32; }));                                   // the main line
    // The evaluation is below beta, or the node ends for another reason.
    CHECK(stored([](Lone& o) { o.alpha = o.eval = -MateBound, o.beta = -MateBound + 1; }));  // a mate score
    CHECK(!stored([](Lone& o) { o.alpha = o.eval = -MateBound + 1, o.beta = -MateBound + 2; }));
    CHECK(stored([](Lone& o) { o.pos = fromFen(TwoAnswers), o.known = A8a7; }));  // in check
}

TEST_CASE("singular extension: the depth of the search without the Table move") {
    // It ends the node, as b1c1 is good enough too. With 8 left it has 3, so 2 after b1c1. With 9 left it has 4.
    for (const int depth : {8, 9}) {
        CAPTURE(depth);
        Lone w{.pos = twoMoves(), .known = B1a1, .alpha = 31, .beta = 32, .others = 40, .depth = depth, .hitDepth = 6};
        w.less = 5;  // the entries have just enough
        CHECK(look(w).more == "");
        w.less = 6;
        CHECK(look(w).more == "b1c1 ");
        CHECK(!look(w).stored);
    }
}

TEST_CASE("singular extension: a stop during the search without the Table move ends everything at once") {
    // The node is the first position, the same without b1a1 the second, and those after b1c1 come next.
    Lone w{.pos = twoMoves(), .known = B1a1, .alpha = 60, .beta = 61, .less = 6};
    const std::uint64_t all = Inside::nodes(look(w).engine->searcher);
    REQUIRE(all > 5);
    for (w.nodeLimit = 1; w.nodeLimit <= all; ++w.nodeLimit) {
        CAPTURE(w.nodeLimit);
        const Looked found = look(w);
        CHECK(Inside::nodes(found.engine->searcher) == w.nodeLimit);
        CHECK(found.result == 0);
        CHECK(!found.stored);
    }
}

TEST_CASE("singular extension: the best line of the search without the Table move is forgotten") {
    // Without b1a1, b1c1 is good enough. But neither beats White's alpha of 100, so the node has no new best move.
    const Looked found = look({.pos = twoMoves(), .known = B1a1, .alpha = 100, .beta = 101, .others = 40});
    CHECK(text(found.engine->table.probe(twoMoves().key(), 0)) == "b1a1, at most 50, eval -1, depth 8");
    CHECK(Inside::frame(found.engine->searcher, 1).lineLength == 0);
}

TEST_CASE("singular extension: the search without a move does not use what Table says about the node") {
    const Lone w{.pos = twoMoves(), .known = B1a1, .alpha = 33, .beta = 34, .hitDepth = 100};
    for (const int others : {20, 40}) {
        CAPTURE(others);
        Lone other = w;
        other.others = others;
        const Looked found = look(other, B1a1, 3);
        CHECK(found.result == others);
        CHECK(!found.stored);
    }
    // Black in check: no second extension, so an entry with a depth of 2 is enough after b7.
    const Lone check{.pos = fromFen(TwoAnswers), .known = A8a7, .alpha = 33, .beta = 34};
    CHECK(look(check, A8a7, 3).result == 33);
    CHECK(look(check, A8a7, 3).more == "");
}

TEST_CASE("singular extension: the search without a move does not end early because the position is good") {
    // Reverse futility would return the evaluation, and the pass would give 5000.
    for (const int eval : {40, 5000}) {
        CAPTURE(eval);
        Lone w{.pos = twoMoves(), .known = B1a1, .alpha = 33, .beta = 34, .others = -5000, .eval = eval};
        CHECK(look(w, B1a1, 3).result == -5000);
        CHECK(look(w, B1a1, 6).result == -5000);
    }
}

TEST_CASE("singular extension: the search without a move does not look for a singular one") {
    // It would find that b1c1 reaches 34, and return that.
    const Lone w{.pos = twoMoves(), .known = B1a1, .alpha = 0, .beta = 1, .others = 40, .hitDepth = 100};
    CHECK(look(w, B1a1, 8).result == 40);
}

TEST_CASE("singular extension: the move left out counts nowhere") {
    // b1c1 ends the node. The histories get better for it, and not worse for b1a1.
    const Lone w{.pos = twoMoves(), .known = B1a1, .alpha = 33, .beta = 34, .others = 40};
    const Looked found = look(w, B1a1, 3);
    CHECK(Inside::frame(found.engine->searcher, 1).killers[0] == B1c1);
    const FollowUps& after = *Inside::followUps(found.engine->searcher, 1, 1);
    CHECK(after[makePiece(White, King)][B1c1.to()] > 0);
    CHECK(after[makePiece(White, King)][B1a1.to()] == 0);
    // Five moves. Without one of them, only the last is the fourth, and gets one less. The entries are enough for that.
    const Lone five{.pos = fromFen("k7/8/6p1/6P1/8/8/K7/8 w - - 0 1"), .known = makeMove(8, 0), .alpha = 60, .beta = 61,
                    .less = 1};
    REQUIRE(childrenOf(five.pos).size() == 5);
    const std::string more = look(five, five.known, 3).more;
    CAPTURE(more);
    CHECK(more.size() == 3 * 5);
}

TEST_CASE("singular extension: a position that is good enough by itself comes first") {
    const Lone w{.pos = twoMoves(), .known = B1a1, .alpha = 33, .beta = 34, .others = 34, .eval = 5000};
    CHECK(look(w).result == 5000);
}

// The most depth in Table for a position after `plies` half-moves, compared with what the depth of the root and the
// checks on the way there allow. Only a singular extension gives more than that.
static int extraDepth(const Table& table, const Position& pos, int depth, int plies) {
    if (plies == 0) {
        const auto hit = table.probe(pos.key(), 0);
        return hit ? hit->depth - depth : -MaxPly;
    }
    int most = -MaxPly;
    for (const Position& next : childrenOf(pos))
        most = std::max(most, extraDepth(table, next, depth - 1 + next.inCheck(), plies - 1));
    return most;
}

TEST_CASE("singular extension: mates are still found at depth 10, where it is used") {
    const Position matedNext = fromFen("7k/1R6/8/8/8/8/R7/6K1 b - - 0 1");
    const auto engine = std::make_unique<Engine>(Features{});
    CHECK(searchTo(*engine, 10, matedNext).result.score == -(Mate - 2));
    CHECK(extraDepth(engine->table, matedNext, 10, 3) == 1);
    CHECK(searchTo(*std::make_unique<Engine>(Features{}), 10, fromFen("7k/6Q1/6K1/8/8/8/8/8 b - - 0 1")).result.score ==
          -Mate);
    CHECK(searchTo(*std::make_unique<Engine>(Features{}), 10, fromFen("7k/5Q2/8/6K1/8/8/8/8 b - - 0 1")).result.score ==
          0);

    // Mate in 1, from the root and one half-move later. There Table has the mating move, with a score that is no mate
    // but that no other move reaches. So the mating move gets the extension.
    const Position mate = fromFen("6k1/5ppp/8/8/8/8/5PPP/3R2K1 w - - 0 1");
    const Move d1d8 = makeMove(3, 59);
    const auto second = std::make_unique<Engine>(Features{});
    CHECK(searchTo(*second, 10, mate).result.score == Mate - 1);
    second->table.clear();
    plant(second->table, mate, 2000, evaluate(mate), 7, d1d8, Bound::Lower);
    Inside::prepare(second->searcher, 10);
    CHECK(Inside::search(second->searcher, mate, 10, -Infinite, Infinite, 1) == Mate - 2);
    CHECK(second->table.probe(after(mate, {d1d8}).key(), 0)->depth == 11);  // 10 without it, as this is check
}

// 20 seconds under asan.
TEST_CASE("singular extension: mate in 2 is still found at depth 10, where it is used" * doctest::test_suite("slow")) {
    const Position pos = fromFen("7k/8/8/8/8/8/R7/1R4K1 w - - 0 1");
    const auto engine = std::make_unique<Engine>(Features{});
    CHECK(searchTo(*engine, 10, pos).result.score == Mate - 3);
    CHECK(extraDepth(engine->table, pos, 10, 3) == 1);
}

// Over a minute under asan until later shortcuts make the search smaller.
TEST_CASE("with everything on, 1,000 positions from random games give only legal moves" *
          doctest::test_suite("slow")) {
    const auto engine = std::make_unique<Engine>(Features{});
    int seen = 0, searched = 0;
    playRandomGames([&](const Position&, Move, const Position& root) {
        MoveList legal;
        generateLegal(root, legal);
        if (searched == 1000 || legal.size == 0 || ++seen % 6 != 0) return;
        ++searched;
        const Outcome outcome = searchTo(*engine, 6, root);
        Position pos = root;
        for (const Move m : outcome.infos.back().line) {
            CAPTURE(root.toFen());
            REQUIRE(isLegal(pos, m));
            pos.play(m);
        }
    });
    CHECK(searched == 1000);
}

TEST_SUITE_END();
