#include "moveorder.h"

#include "attacks.h"
#include "random_games.h"
#include "shortcuts.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <climits>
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

constexpr History NoHistory{};

// These moves in the order they are picked.
static MoveList pickAll(const Position& pos, MoveList moves, Move first = {}, const Move (&killers)[2] = {},
                        const History& history = NoHistory) {
    int scores[256];
    scoreMoves(pos, moves, first, killers, history, {}, scores);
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
    const Position pos = fromFen("n7/1P6/7k/3q4/8/8/8/K2Q4 w - - 0 1");
    CHECK(toText(pickAll(pos, generated(pos, Gen::Noisy))) == "b7a8q d1d5 b7b8q b7a8r b7a8b b7a8n");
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
        scoreMoves(pos, moves, Move{}, {}, NoHistory, {}, scores);
        std::vector<int> order(std::size_t(moves.size));
        std::iota(order.begin(), order.end(), 0);
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return scores[a] > scores[b]; });
        MoveList expected;
        for (const int i : order) expected.add(moves.moves[i]);
        CHECK(toText(pickAll(pos, moves)) == toText(expected));

        // The list has all noisy moves first. The quiet ones after them stay in their order.
        const int noisy = generated(pos, Gen::Noisy).size;
        std::erase_if(order, [&](int i) { return i < noisy; });
        CHECK(std::is_sorted(order.begin(), order.end()));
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

TEST_CASE("the order is: the move to try first, noisy moves, the two killers, other quiet moves") {
    const Position pos = fromFen("7k/8/8/3p4/4P3/8/8/K7 w - - 0 1");
    const MoveList moves = generated(pos, Gen::All);
    const Move exd5 = makeMove(28, 35), a1a2 = makeMove(0, 8), a1b1 = makeMove(0, 1), a1b2 = makeMove(0, 9),
               e4e5 = makeMove(28, 36), missing = makeMove(8, 16);
    REQUIRE(toText(pickAll(pos, moves)) == "e4d5 e4e5 a1b1 a1a2 a1b2");
    CHECK(toText(pickAll(pos, moves, {}, {a1b2, a1a2})) == "e4d5 a1b2 a1a2 e4e5 a1b1");
    CHECK(toText(pickAll(pos, moves, {}, {a1a2, a1b2})) == "e4d5 a1a2 a1b2 e4e5 a1b1");
    CHECK(toText(pickAll(pos, moves, {}, {a1b2, {}})) == "e4d5 a1b2 e4e5 a1b1 a1a2");
    CHECK(toText(pickAll(pos, moves, a1b1, {a1b2, a1a2})) == "a1b1 e4d5 a1b2 a1a2 e4e5");
    // A killer that is also the move to try first, that cannot be played here, or that is a capture here
    CHECK(toText(pickAll(pos, moves, a1b2, {a1b2, a1a2})) == "a1b2 e4d5 a1a2 e4e5 a1b1");
    CHECK(toText(pickAll(pos, moves, a1a2, {a1b2, a1a2})) == "a1a2 e4d5 a1b2 e4e5 a1b1");
    CHECK(toText(pickAll(pos, moves, {}, {missing, a1a2})) == "e4d5 a1a2 e4e5 a1b1 a1b2");
    CHECK(toText(pickAll(pos, moves, {}, {exd5, a1a2})) == "e4d5 a1a2 e4e5 a1b1 a1b2");

    int scores[256];
    scoreMoves(pos, moves, a1b1, {a1b2, a1a2}, NoHistory, {}, scores);
    auto scoreOf = [&](Move m) { return scores[std::find(moves.moves, moves.moves + moves.size, m) - moves.moves]; };
    CHECK(scoreOf(a1b1) == 1 << 30);
    CHECK(scoreOf(exd5) == (1 << 28) + 16 * 100);
    CHECK(scoreOf(a1b2) == (1 << 27) + 1);
    CHECK(scoreOf(a1a2) == 1 << 27);
    CHECK(scoreOf(e4e5) == 0);
}

TEST_CASE("other quiet moves are in the order of their history, all of them after the killers") {
    const Position pos = fromFen("7k/8/8/3p4/4P3/8/8/K7 w - - 0 1");
    const MoveList moves = generated(pos, Gen::All);
    const Move exd5 = makeMove(28, 35), a1a2 = makeMove(0, 8), a1b2 = makeMove(0, 9), e4e5 = makeMove(28, 36);
    History history{};
    auto set = [&](Color side, Move m, int value) { history[side][m.from()][m.to()] = std::int16_t(value); };
    set(White, a1b2, 2);
    set(White, a1a2, 1);
    set(White, e4e5, -1);
    CHECK(toText(pickAll(pos, moves, {}, {}, history)) == "e4d5 a1b2 a1a2 a1b1 e4e5");

    // The limits stay inside the group. A capture, a killer and the move to try first do not look at it.
    set(White, a1b2, 16384);
    set(White, a1a2, -16384);
    set(White, exd5, -16384);
    CHECK(toText(pickAll(pos, moves, {}, {e4e5, a1a2}, history)) == "e4d5 e4e5 a1a2 a1b2 a1b1");
    CHECK(toText(pickAll(pos, moves, a1a2, {e4e5, {}}, history)) == "a1a2 e4d5 e4e5 a1b2 a1b1");
    int scores[256];
    scoreMoves(pos, moves, {}, {}, history, {}, scores);
    auto scoreOf = [&](Move m) { return scores[std::find(moves.moves, moves.moves + moves.size, m) - moves.moves]; };
    CHECK(scoreOf(a1b2) == 16384);
    CHECK(scoreOf(a1a2) == -16384);
    CHECK(scoreOf(exd5) == (1 << 28) + 16 * 100);

    // The other side has its own.
    History others{};
    others[Black][0][9] = 100;
    CHECK(toText(pickAll(pos, moves, {}, {}, others)) == "e4d5 e4e5 a1b1 a1a2 a1b2");
    const Position black = fromFen("7K/8/8/3p4/4P3/8/8/k7 b - - 0 1");
    CHECK(toText(pickAll(black, generated(black, Gen::Quiet), {}, {}, others)).starts_with("a1b2 "));
}

TEST_CASE("the whole order: Table move, good noisy moves, killers, history, losing noisy moves") {
    // The pawn on d5 is covered by e6, the knight on g4 by h5, and a8 covers b8.
    const Position pos = fromFen("r7/1P5k/4p3/3p3p/4P1n1/3R3B/8/K7 w - - 0 1");
    const MoveList moves = generated(pos, Gen::All);
    const Move a1a2 = makeMove(0, 8), a1b2 = makeMove(0, 9), h3g2 = makeMove(23, 14), d3d5 = makeMove(19, 35);
    History history{};
    for (auto& to : history[White])
        for (std::int16_t& value : to) value = -16384;
    history[White][0][1] = -16383;  // a1b1
    auto order = [&](Move first) { return ' ' + toText(pickAll(pos, moves, first, {a1b2, a1a2}, history)) + ' '; };

    // h3g4 is an even exchange, which counts as good. b7b8q would lose the pawn, and d3d5 a rook for a pawn.
    const std::string usual = order({}), start = " b7a8q b7a8r b7a8b b7a8n h3g4 e4d5 a1b2 a1a2 a1b1 ";
    CHECK(usual.starts_with(start));
    CHECK(usual.ends_with(" b7b8q d3d5 "));
    // The Table move comes first, even if it is a losing capture or a quiet move.
    CHECK(order(d3d5).starts_with(" d3d5" + start));
    CHECK(order(d3d5).ends_with(" b7b8q "));
    CHECK(order(h3g2).starts_with(" h3g2" + start));

    int scores[256];
    scoreMoves(pos, moves, {}, {}, history, {}, scores);
    auto scoreOf = [&](Move m) { return scores[std::find(moves.moves, moves.moves + moves.size, m) - moves.moves]; };
    CHECK(scoreOf(makeMove(23, 30)) == (1 << 28) + 16 * 300 - Bishop);
    CHECK(scoreOf(d3d5) == -(1 << 28) + 16 * 100 - Rook);
    CHECK(scoreOf(makeMove(49, 57, Promotion, Queen)) == -(1 << 28) + 16 * 800);
}

TEST_CASE("continuation history is added to history, for the last move and for the one before it") {
    const Position pos = fromFen("6k1/2P4p/8/3p4/4P3/8/8/K6R w - - 0 1");
    const MoveList moves = generated(pos, Gen::All);
    const Move a1b1 = makeMove(0, 1), a1a2 = makeMove(0, 8), a1b2 = makeMove(0, 9), h1b1 = makeMove(7, 1),
               c7c8n = makeMove(50, 58, Promotion, Knight);
    const Piece king = makePiece(White, King), rook = makePiece(White, Rook), pawn = makePiece(White, Pawn);
    History history{};
    history[White][0][8] = 10;
    FollowUps last{}, beforeIt{};
    last[king][1] = 7;
    last[king][9] = 3;
    last[pawn][58] = 5;  // a promotion counts for the pawn
    last[makePiece(White, Knight)][58] = 1000;
    last[makePiece(Black, King)][1] = 1000;
    beforeIt[king][1] = 4;
    beforeIt[king][8] = -20;
    beforeIt[rook][1] = 6;
    auto scoresWith = [&](const FollowUps* a, const FollowUps* b) {
        int scores[256];
        scoreMoves(pos, moves, {}, {}, history, {a, b}, scores);
        std::vector<int> found;
        for (const Move m : {a1b1, a1a2, a1b2, h1b1, c7c8n})
            found.push_back(scores[std::find(moves.moves, moves.moves + moves.size, m) - moves.moves]);
        return found;
    };
    CHECK(scoresWith(nullptr, nullptr) == std::vector{0, 10, 0, 0, 0});
    CHECK(scoresWith(&last, nullptr) == std::vector{7, 10, 3, 0, 5});
    CHECK(scoresWith(nullptr, &beforeIt) == std::vector{4, -10, 0, 6, 0});
    CHECK(scoresWith(&last, &beforeIt) == std::vector{11, -10, 3, 6, 5});

    // At the limits, other quiet moves still come after the killers and before the captures that lose material.
    auto order = [&](int limit) {
        for (auto& from : history[White])
            for (std::int16_t& value : from) value = std::int16_t(limit);
        for (FollowUps* part : {&last, &beforeIt})
            for (auto& to : *part)
                for (std::int16_t& value : to) value = std::int16_t(limit);
        int scores[256];
        scoreMoves(pos, moves, {}, {a1b1, a1a2}, history, {&last, &beforeIt}, scores);
        CHECK(scores[std::find(moves.moves, moves.moves + moves.size, a1b2) - moves.moves] == 3 * limit);
        MoveList sorted = moves;
        std::string text;
        for (int i = 0; i < sorted.size; ++i) text += toText(pickMove(sorted, scores, i)) + ' ';
        return text;
    };
    for (const int limit : {-16384, 16384}) {
        CAPTURE(limit);
        CHECK(order(limit).find(" e4d5 a1b1 a1a2 ") != std::string::npos);
        CHECK(order(limit).ends_with(" h1h7 "));
    }
}

TEST_CASE("the history bonus grows with depth up to 1600") {
    CHECK(historyBonus(1) == 150);
    CHECK(historyBonus(10) == 1500);
    CHECK(historyBonus(11) == 1600);
    CHECK(historyBonus(MaxPly) == 1600);
}

TEST_CASE("history never leaves -16384 to 16384, whatever the updates") {
    auto updated = [](int value, int bonus) {
        auto stored = std::int16_t(value);
        updateHistory(stored, bonus);
        return int(stored);
    };
    CHECK(updated(0, 150) == 150);
    CHECK(updated(0, -150) == -150);
    CHECK(updated(8192, 1600) == 8192 + 1600 - 800);
    CHECK(updated(8192, -1600) == 8192 - 1600 - 800);
    CHECK(updated(-8192, 1600) == -8192 + 1600 + 800);

    // From every value inside, every possible update stays inside. So any sequence does.
    int wrong = 0;
    for (int value = -16384; value <= 16384; ++value)
        for (int depth = 1; depth <= 11; ++depth) {
            const int up = updated(value, historyBonus(depth)), down = updated(value, -historyBonus(depth));
            wrong += up > 16384 || up < value || down < -16384 || down > value;
        }
    CHECK(wrong == 0);
}

static Move findMove(const Position& pos, std::string_view text) {
    MoveList moves;
    generateLegal(pos, moves);
    for (int i = 0; i < moves.size; ++i)
        if (toText(moves.moves[i]) == text) return moves.moves[i];
    FAIL("no legal move ", text, " in ", pos.toFen());
    return {};
}

TEST_CASE("exchange evaluation: cases worked out by hand") {
    struct Case {
        std::string_view fen, move;
        int value;
        std::string_view why;
    };
    constexpr Case Cases[] = {
        // Nothing takes back
        {"7k/8/8/3p4/8/8/8/K2R4 w - - 0 1", "d1d5", 100, "a free pawn"},
        {"7k/8/8/8/8/8/8/K2R4 w - - 0 1", "d1d5", 0, "a quiet move to a safe square"},
        {"4k3/8/8/8/8/8/8/4K2R w K - 0 1", "e1g1", 0, "castling"},
        // One side takes back
        {"7k/8/4p3/3p4/8/8/8/K2R4 w - - 0 1", "d1d5", -400, "a rook for a pawn"},
        {"7k/8/4p3/3n4/8/4N3/8/K7 w - - 0 1", "e3d5", 0, "a knight for a knight"},
        {"7k/8/4p3/3n4/8/8/6B1/K7 w - - 0 1", "g2d5", 0, "a bishop for a knight"},
        {"7k/8/4p3/3r4/8/4N3/8/K7 w - - 0 1", "e3d5", 200, "a knight for a rook"},
        {"7k/8/4p3/3q4/8/8/8/K2R4 w - - 0 1", "d1d5", 400, "a rook for a queen"},
        // Quiet moves to an attacked square
        {"7k/8/4p3/8/8/8/8/K2R4 w - - 0 1", "d1d5", -500, "gives away a rook"},
        {"7k/8/4p3/8/8/8/8/K2Q4 w - - 0 1", "d1d5", -900, "gives away a queen"},
        {"7k/8/4p3/8/3P4/8/8/K7 w - - 0 1", "d4d5", -100, "gives away a pawn"},
        {"7k/8/4p3/8/2P5/4N3/8/K7 w - - 0 1", "e3d5", -200, "a knight for a pawn"},
        {"7k/3r4/8/8/2P5/8/8/K2R4 w - - 0 1", "d1d5", 0, "a covered rook: taking it would lose a rook too"},
        {"7k/3q4/8/8/2P5/8/8/K2R4 w - - 0 1", "d1d5", 0, "a covered rook: the queen does not take it"},
        // Several captures
        {"3r3k/8/8/3p4/8/8/3R4/K2R4 w - - 0 1", "d2d5", 100, "the rook behind covers the first"},
        {"3r3k/3r4/8/3p4/8/8/3R4/K2R4 w - - 0 1", "d2d5", -400, "both sides have a rook behind a rook"},
        {"3q3k/3r4/8/3p4/8/8/3R4/K2R4 w - - 0 1", "d2d5", -400, "the queen takes last, and nothing takes it"},
        {"3r3k/3q4/8/3p4/8/8/3R4/K2R4 w - - 0 1", "d2d5", 0, "the queen has to take first, and is lost for a rook"},
        {"7k/6b1/8/4p3/8/2B5/1Q6/K7 w - - 0 1", "c3e5", 100, "the queen behind the bishop"},
        {"7k/8/3p4/4p3/3P4/8/1B6/K7 w - - 0 1", "d4e5", 100, "the bishop appears when the pawn leaves"},
        {"3r2k1/8/8/3p4/8/5B2/8/K2R3B w - - 0 1", "d1d5", 100, "the bishop covers the rook"},
        {"4k3/8/2n5/4p3/8/3N4/8/K3R3 w - - 0 1", "d3e5", 100, "a knight and a rook against a knight"},
        {"4k3/8/2np4/4p3/8/3N4/8/K3R3 w - - 0 1", "d3e5", -200, "white stops, as its rook would be lost"},
        // Least valuable first: black must take with the pawn, not with the queen
        {"3q3k/8/4p3/3p4/8/8/3R4/K2R4 w - - 0 1", "d2d5", -400, "the pawn takes, and the queen covers it"},
        // Black takes with the knight, and White stops, as its queen would be lost to the bishop on d3. If Black
        // took with that bishop, ours on e2 could take back
        {"r3k2r/p2p1pb1/1npqpnp1/2QPN3/1p2P3/2Nb3p/PPPBBPPP/R3K2R w KQkq - 0 4", "e5c4", -300, "knight before bishop"},
        // Kings
        {"8/8/3k4/4p3/8/8/8/K3R3 w - - 0 1", "e1e5", -400, "the king takes back"},
        {"8/8/3k4/4p3/8/8/4R3/K3R3 w - - 0 1", "e2e5", 100, "the king cannot take a covered rook"},
        {"8/8/3k4/4p3/8/8/1B6/K3R3 w - - 0 1", "e1e5", 100, "the king cannot take a rook covered by a bishop"},
        {"3r3k/8/8/3p4/4K3/8/8/3R4 w - - 0 1", "d1d5", 100, "our king covers: a rook for a rook"},
        {"3r3k/3r4/8/3p4/4K3/8/8/3R4 w - - 0 1", "d1d5", -400, "our king cannot take back the second time"},
        {"7k/8/8/3p4/4K3/8/8/8 w - - 0 1", "e4d5", 100, "the king itself captures"},
        // En passant
        {"7k/8/8/3pP3/8/8/8/K7 w - d6 0 2", "e5d6", 100, "nothing takes back"},
        {"7k/2p5/8/3pP3/8/8/8/K7 w - d6 0 2", "e5d6", 0, "a pawn takes back"},
        {"3r3k/8/8/3pP3/8/8/8/K2R4 w - d6 0 2", "e5d6", 100, "the rook sees through both squares left empty"},
        // Promotion by the move itself
        {"7k/1P6/8/8/8/8/8/K7 w - - 0 1", "b7b8q", 800, "a free queen"},
        {"7k/1P6/8/8/8/8/8/K7 w - - 0 1", "b7b8n", 200, "a free knight"},
        {"r6k/1P6/8/8/8/8/8/7K w - - 0 1", "b7b8q", -100, "the new queen is taken: only the pawn is lost"},
        {"r6k/1P6/8/8/8/8/8/7K w - - 0 1", "b7b8r", -100, "the new rook is taken: only the pawn is lost"},
        {"r6k/1P6/8/8/8/8/8/7K w - - 0 1", "b7a8q", 1300, "takes a rook as well"},
        {"r2r3k/1P6/8/8/8/8/8/7K w - - 0 1", "b7a8q", 400, "takes a rook, and the queen is taken"},
        {"r6k/1P6/8/8/8/8/8/1R5K w - - 0 1", "b7b8q", 400, "the rook behind the pawn takes back"},
        // A pawn that takes back on the last rank stays a pawn. As a queen, it would make this worth 300.
        {"1n2r2k/2P5/8/8/8/8/8/KQ6 w - - 0 1", "b1b8", -100, "a queen for a knight and a rook"},
    };
    for (const Case& c : Cases) {
        CAPTURE(c.fen);
        CAPTURE(c.move);
        CAPTURE(c.why);
        const Position white = fromFen(c.fen), black = swapColors(white);
        std::string mirrored(c.move);
        for (const std::size_t i : {1, 3}) mirrored[i] = char('1' + '8' - mirrored[i]);
        const Move w = findMove(white, c.move), b = findMove(black, mirrored);
        for (const int threshold : {INT_MIN, -1000, c.value - 1, c.value}) {
            CHECK(seeAtLeast(white, w, threshold));
            CHECK(seeAtLeast(black, b, threshold));
        }
        for (const int threshold : {c.value + 1, 2000, INT_MAX}) {
            CHECK_FALSE(seeAtLeast(white, w, threshold));
            CHECK_FALSE(seeAtLeast(black, b, threshold));
        }
    }
}

// The same rules, written the slow and obvious way: the exact result, with every attacker looked up from its own square.
struct SlowExchange {
    static constexpr int Values[] = {100, 300, 300, 500, 900, 0};
    Piece board[64];
    Square target;

    Square leastAttacker(Color side) const {
        Bitboard occupied = 0;
        for (Square s = 0; s < 64; ++s)
            if (board[s] != NoPiece) occupied |= bit(s);
        for (int t = Pawn; t <= King; ++t)
            for (Square s = 0; s < 64; ++s) {
                if (board[s] != makePiece(side, PieceType(t))) continue;
                const Bitboard reach = t == Pawn     ? attacks::pawn(side, s)
                                       : t == Knight ? attacks::knight(s)
                                       : t == Bishop ? attacks::bishop(s, occupied)
                                       : t == Rook   ? attacks::rook(s, occupied)
                                       : t == Queen  ? attacks::queen(s, occupied)
                                                     : attacks::king(s);
                if (reach & bit(target)) return s;
            }
        return NoSquare;
    }

    // What `side` wins by capturing on the target, or 0 if it is better to stop.
    int best(Color side) const {
        const Square from = leastAttacker(side);
        if (from == NoSquare) return 0;
        SlowExchange after = *this;
        after.board[target] = board[from];
        after.board[from] = NoPiece;
        if (typeOf(board[from]) == King && after.leastAttacker(opposite(side)) != NoSquare) return 0;
        return std::max(0, Values[typeOf(board[target])] - after.best(opposite(side)));
    }
};

static int slowExchange(const Position& pos, Move m) {
    SlowExchange after;
    after.target = m.to();
    for (Square s = 0; s < 64; ++s) after.board[s] = pos.pieceOn(s);
    int gain = 0;
    const Square captured = m.kind() == EnPassant ? m.to() ^ 8 : m.to();
    if (after.board[captured] != NoPiece) gain = SlowExchange::Values[typeOf(after.board[captured])];
    after.board[captured] = NoPiece;
    after.board[m.to()] = after.board[m.from()];
    after.board[m.from()] = NoPiece;
    if (m.kind() == Promotion) {
        gain += SlowExchange::Values[m.promotion()] - SlowExchange::Values[Pawn];
        after.board[m.to()] = makePiece(pos.sideToMove(), m.promotion());
    }
    return gain - after.best(opposite(pos.sideToMove()));
}

TEST_CASE("exchange evaluation: equals a slow version in random games") {
    playRandomGames([](const Position& pos, Move, const Position&) {
        MoveList moves;
        generateLegal(pos, moves);
        for (int i = 0; i < moves.size; ++i) {
            const int value = slowExchange(pos, moves.moves[i]);
            if (seeAtLeast(pos, moves.moves[i], value) && !seeAtLeast(pos, moves.moves[i], value + 1)) continue;
            FAIL_CHECK(pos.toFen(), " ", toText(moves.moves[i]), " is worth ", value);
        }
    });
}

TEST_SUITE_END();
