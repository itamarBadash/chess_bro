#include "random_games.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

using namespace cb;

TEST_SUITE_BEGIN("movegen");

static Position fromFen(std::string_view fen) {
    std::string error;
    const auto pos = Position::fromFen(fen, error);
    REQUIRE_MESSAGE(pos.has_value(), fen, ": ", error);
    return *pos;
}

// "e2e4 e5d6ep e1g1castle": the moves in order, with the kinds that UCI text does not show.
static std::string text(const MoveList& list) {
    std::string result;
    for (int i = 0; i < list.size; ++i) {
        const Move m = list.moves[i];
        if (i) result += ' ';
        result += toText(m);
        if (m.kind() == EnPassant) result += "ep";
        if (m.kind() == Castling) result += "castle";
    }
    return result;
}

static MoveList legal(std::string_view fen) {
    MoveList list;
    generateLegal(fromFen(fen), list);
    return list;
}

static MoveList generated(const Position& pos, Gen kind) {
    MoveList list;
    generate(pos, kind, list);
    return list;
}

// Checks the exact moves of each group, in order, and that isNoisy agrees with the group.
static void checkMoves(std::string_view fen, const std::string& noisy, const std::string& quiet) {
    CAPTURE(fen);
    const Position pos = fromFen(fen);
    const MoveList noisyMoves = generated(pos, Gen::Noisy), quietMoves = generated(pos, Gen::Quiet);
    CHECK(text(noisyMoves) == noisy);
    CHECK(text(quietMoves) == quiet);
    CHECK(text(generated(pos, Gen::All)) == noisy + (noisy.empty() || quiet.empty() ? "" : " ") + quiet);
    for (int i = 0; i < noisyMoves.size; ++i) CHECK(isNoisy(pos, noisyMoves.moves[i]));
    for (int i = 0; i < quietMoves.size; ++i) CHECK_FALSE(isNoisy(pos, quietMoves.moves[i]));
}

TEST_CASE("each piece type alone") {
    const std::string knight = "d4c2 d4e2 d4b3 d4f3 d4b5 d4f5 d4c6 d4e6";
    const std::string bishop = "d4a1 d4g1 d4b2 d4f2 d4c3 d4e3 d4c5 d4e5 d4b6 d4f6 d4a7 d4g7 d4h8";
    const std::string rook = "d4d1 d4d2 d4d3 d4a4 d4b4 d4c4 d4e4 d4f4 d4g4 d4h4 d4d5 d4d6 d4d7 d4d8";
    const std::string queen =
        "d4a1 d4d1 d4g1 d4b2 d4d2 d4f2 d4c3 d4d3 d4e3 d4a4 d4b4 d4c4 d4e4 d4f4 d4g4 d4h4 "
        "d4c5 d4d5 d4e5 d4b6 d4d6 d4f6 d4a7 d4d7 d4g7 d4d8 d4h8";
    const std::string king = "d4c3 d4d3 d4e3 d4c4 d4e4 d4c5 d4d5 d4e5";
    const std::string kingH1 = " h1g1 h1g2 h1h2";

    checkMoves("k7/8/8/8/3N4/8/8/7K w - - 0 1", "", knight + kingH1);
    checkMoves("K7/8/8/8/3n4/8/8/7k b - - 0 1", "", knight + kingH1);
    checkMoves("k7/8/8/8/3B4/8/8/7K w - - 0 1", "", bishop + kingH1);
    checkMoves("K7/8/8/8/3b4/8/8/7k b - - 0 1", "", bishop + kingH1);
    checkMoves("k7/8/8/8/3R4/8/8/7K w - - 0 1", "", rook + kingH1);
    checkMoves("K7/8/8/8/3r4/8/8/7k b - - 0 1", "", rook + kingH1);
    checkMoves("k7/8/8/8/3Q4/8/8/7K w - - 0 1", "", queen + kingH1);
    checkMoves("K7/8/8/8/3q4/8/8/7k b - - 0 1", "", queen + kingH1);
    checkMoves("k7/8/8/8/3K4/8/8/8 w - - 0 1", "", king);
    checkMoves("K7/8/8/8/3k4/8/8/8 b - - 0 1", "", king);
}

TEST_CASE("pieces capture enemies and are blocked by their own side") {
    // Own pawns on c2 and e2 block the knight, and enemy knights in front stop those pawns.
    checkMoves("7k/8/4p3/8/3N4/1pn1n3/2P1P3/K7 w - - 0 1", "c2b3 d4b3 d4e6",
               "d4f3 d4b5 d4f5 d4c6 a1b1 a1a2 a1b2");
    checkMoves("7k/8/8/2p1p3/3Q4/2P1P3/8/K7 w - - 0 1", "d4c5 d4e5",
               "c3c4 e3e4 d4d1 d4d2 d4d3 d4a4 d4b4 d4c4 d4e4 d4f4 d4g4 d4h4 d4d5 d4d6 d4d7 d4d8 a1b1 a1a2 a1b2");
    checkMoves("K7/8/8/8/8/8/1P6/k7 b - - 0 1", "a1b2", "a1b1 a1a2");
}

TEST_CASE("pawns: single and double push, and blocked") {
    // a: free. c: blocked at once. e: blocked on the second square. g: already moved.
    checkMoves("k7/8/8/8/4n3/2n3P1/P1P1P3/7K w - - 0 1", "", "a2a3 a2a4 e2e3 g3g4 h1g1 h1g2 h1h2");
    checkMoves("7k/p1p1p3/2N3p1/4N3/8/8/8/K7 b - - 0 1", "", "g6g5 a7a5 a7a6 e7e6 h8g7 h8h7 h8g8");
}

TEST_CASE("pawns: captures, also at the board edges") {
    checkMoves("k7/8/8/pp1p1ppp/P3P2P/8/8/7K w - - 0 1", "a4b5 e4d5 e4f5 h4g5", "e4e5 h1g1 h1g2 h1h2");
    checkMoves("7k/8/8/p3p2p/PP1P1PPP/8/8/K7 b - - 0 1", "a5b4 e5d4 e5f4 h5g4", "e5e4 h8g7 h8h7 h8g8");
}

TEST_CASE("pawns: promotion") {
    // Only a queen is noisy when nothing is captured.
    checkMoves("n1r5/1P6/8/8/8/8/8/K6k w - - 0 1",
               "b7a8q b7a8r b7a8b b7a8n b7b8q b7c8q b7c8r b7c8b b7c8n", "b7b8r b7b8b b7b8n a1b1 a1a2 a1b2");
    checkMoves("k6K/8/8/8/8/8/1p6/N1R5 b - - 0 1",
               "b2a1q b2a1r b2a1b b2a1n b2b1q b2c1q b2c1r b2c1b b2c1n", "b2b1r b2b1b b2b1n a8a7 a8b7 a8b8");
    // From the a and h files
    checkMoves("1n4n1/P6P/8/8/8/8/8/K6k w - - 0 1",
               "a7a8q a7b8q a7b8r a7b8b a7b8n h7g8q h7g8r h7g8b h7g8n h7h8q",
               "a7a8r a7a8b a7a8n h7h8r h7h8b h7h8n a1b1 a1a2 a1b2");
    checkMoves("k6K/8/8/8/8/8/p6p/1N4N1 b - - 0 1",
               "a2a1q a2b1q a2b1r a2b1b a2b1n h2g1q h2g1r h2g1b h2g1n h2h1q",
               "a2a1r a2a1b a2a1n h2h1r h2h1b h2h1n a8a7 a8b7 a8b8");
    // Blocked
    checkMoves("1n6/1P6/8/8/8/8/8/K6k w - - 0 1", "", "a1b1 a1a2 a1b2");
    checkMoves("k6K/8/8/8/8/8/1p6/1N6 b - - 0 1", "", "a8a7 a8b7 a8b8");
}

TEST_CASE("pawns: en passant") {
    checkMoves("4k3/8/5n2/2PpP3/8/8/8/4K3 w - d6 0 2", "c5d6ep e5d6ep e5f6",
               "c5c6 e5e6 e1d1 e1f1 e1d2 e1e2 e1f2");
    checkMoves("4k3/8/8/8/2pPp3/5N2/8/4K3 b - d3 0 2", "c4d3ep e4d3ep e4f3",
               "c4c3 e4e3 e8d7 e8e7 e8f7 e8d8 e8f8");
    // The same pawns, but the enemy pawn did not just move
    checkMoves("4k3/8/8/2PpP3/8/8/8/4K3 w - - 0 2", "", "c5c6 e5e6 e1d1 e1f1 e1d2 e1e2 e1f2");
}

// Only the castling moves, as plain text
static std::string castlesIn(const MoveList& list) {
    std::string result;
    for (int i = 0; i < list.size; ++i)
        if (list.moves[i].kind() == Castling) result += (result.empty() ? "" : " ") + toText(list.moves[i]);
    return result;
}

static std::string castlingMoves(std::string_view fen) { return castlesIn(generated(fromFen(fen), Gen::All)); }

TEST_CASE("castling: allowed, and last in the quiet group") {
    checkMoves("4k3/8/8/8/8/8/P6P/R3K2R w KQ - 0 1", "",
               "a2a3 a2a4 h2h3 h2h4 a1b1 a1c1 a1d1 h1f1 h1g1 e1d1 e1f1 e1d2 e1e2 e1f2 e1c1castle e1g1castle");
    checkMoves("r3k2r/p6p/8/8/8/8/8/4K3 b kq - 0 1", "",
               "a7a5 a7a6 h7h5 h7h6 a8b8 a8c8 a8d8 h8f8 h8g8 e8d7 e8e7 e8f7 e8d8 e8f8 e8c8castle e8g8castle");
}

TEST_CASE("castling: only with the right") {
    CHECK(castlingMoves("r3k2r/8/8/8/8/8/8/R3K2R w Kkq - 0 1") == "e1g1");
    CHECK(castlingMoves("r3k2r/8/8/8/8/8/8/R3K2R w Qkq - 0 1") == "e1c1");
    CHECK(castlingMoves("r3k2r/8/8/8/8/8/8/R3K2R w kq - 0 1") == "");
    CHECK(castlingMoves("r3k2r/8/8/8/8/8/8/R3K2R b KQk - 0 1") == "e8g8");
    CHECK(castlingMoves("r3k2r/8/8/8/8/8/8/R3K2R b KQq - 0 1") == "e8c8");
    CHECK(castlingMoves("r3k2r/8/8/8/8/8/8/R3K2R b KQ - 0 1") == "");
}

TEST_CASE("castling: every square between king and rook must be empty") {
    for (const char* rank : {"RN2K2R", "R1N1K2R", "R2NK2R", "Rn2K2R"})
        CHECK(castlingMoves("4k3/8/8/8/8/8/8/" + std::string(rank) + " w KQ - 0 1") == "e1g1");
    for (const char* rank : {"R3KN1R", "R3K1NR", "R3K1nR"})
        CHECK(castlingMoves("4k3/8/8/8/8/8/8/" + std::string(rank) + " w KQ - 0 1") == "e1c1");
    for (const char* rank : {"rn2k2r", "r1n1k2r", "r2nk2r", "rN2k2r"})
        CHECK(castlingMoves(std::string(rank) + "/8/8/8/8/8/8/4K3 b kq - 0 1") == "e8g8");
    for (const char* rank : {"r3kn1r", "r3k1nr", "r3k1Nr"})
        CHECK(castlingMoves(std::string(rank) + "/8/8/8/8/8/8/4K3 b kq - 0 1") == "e8c8");
}

TEST_CASE("castling: not out of check or through an attacked square") {
    // Out of check
    CHECK(castlingMoves("4k3/8/8/4r3/8/8/8/R3K2R w KQ - 0 1") == "");
    CHECK(castlingMoves("r3k2r/8/8/8/4R3/8/8/4K3 b kq - 0 1") == "");
    // Through d1 or f1, d8 or f8
    CHECK(castlingMoves("4k3/8/8/3r4/8/8/8/R3K2R w KQ - 0 1") == "e1g1");
    CHECK(castlingMoves("4k3/8/8/5r2/8/8/8/R3K2R w KQ - 0 1") == "e1c1");
    CHECK(castlingMoves("r3k2r/8/8/8/3R4/8/8/4K3 b kq - 0 1") == "e8g8");
    CHECK(castlingMoves("r3k2r/8/8/8/5R2/8/8/4K3 b kq - 0 1") == "e8c8");
    // The rook may pass over an attacked b1 or b8, or start on an attacked square.
    CHECK(castlingMoves("4k3/8/8/1r6/8/8/8/R3K2R w KQ - 0 1") == "e1c1 e1g1");
    CHECK(castlingMoves("r3k2r/8/8/8/1R6/8/8/4K3 b kq - 0 1") == "e8c8 e8g8");
    CHECK(castlingMoves("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1") == "e1c1 e1g1");
}

TEST_CASE("the whole order: noisy before quiet, then by piece type, from square and to square") {
    checkMoves("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", "",
               "a2a3 a2a4 b2b3 b2b4 c2c3 c2c4 d2d3 d2d4 e2e3 e2e4 f2f3 f2f4 g2g3 g2g4 h2h3 h2h4 "
               "b1a3 b1c3 g1f3 g1h3");
    // For Black, a double push goes to the lower square, so it comes before the single push.
    checkMoves("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR b KQkq - 0 1", "",
               "a7a5 a7a6 b7b5 b7b6 c7c5 c7c6 d7d5 d7d6 e7e5 e7e6 f7f5 f7f6 g7g5 g7g6 h7h5 h7h6 "
               "b8a6 b8c6 g8f6 g8h6");

    checkMoves("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
               "g2h3 d5e6 e5g6 e5d7 e5f7 e2a6 f3h3 f3f6",
               "a2a3 a2a4 b2b3 g2g3 g2g4 d5d6 c3b1 c3d1 c3a4 c3b5 e5d3 e5c4 e5g4 e5c6 "
               "d2c1 d2e3 d2f4 d2g5 d2h6 e2d1 e2f1 e2d3 e2c4 e2b5 a1b1 a1c1 a1d1 h1f1 h1g1 "
               "f3d3 f3e3 f3g3 f3f4 f3g4 f3f5 f3h5 e1d1 e1f1 e1c1castle e1g1castle");
    checkMoves("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R b KQkq - 0 1",
               "h3g2 b4c3 e6d5 b6d5 f6e4 f6d5 a6e2",
               "b4b3 g6g5 c7c5 c7c6 d7d6 b6a4 b6c4 b6c8 f6g4 f6h5 f6h7 f6g8 "
               "a6d3 a6c4 a6b5 a6b7 a6c8 g7h6 g7f8 a8b8 a8c8 a8d8 h8h4 h8h5 h8h6 h8h7 h8f8 h8g8 "
               "e7c5 e7d6 e7d8 e7f8 e8d8 e8f8 e8c8castle e8g8castle");
}

TEST_CASE("a full move list: the position with the most legal moves known, 218") {
    CHECK(legal("R6R/3Q4/1Q4Q1/4Q3/2Q4Q/Q4Q2/pp1Q4/kBNN1KB1 w - - 0 1").size == 218);
}

TEST_CASE("legal: castling into check") {
    // generate() leaves this to play().
    CHECK(castlingMoves("4k3/8/8/2r5/8/8/8/R3K2R w KQ - 0 1") == "e1c1 e1g1");
    CHECK(castlesIn(legal("4k3/8/8/2r5/8/8/8/R3K2R w KQ - 0 1")) == "e1g1");
    CHECK(castlesIn(legal("4k3/8/8/6r1/8/8/8/R3K2R w KQ - 0 1")) == "e1c1");
    CHECK(castlesIn(legal("r3k2r/8/8/8/2R5/8/8/4K3 b kq - 0 1")) == "e8g8");
    CHECK(castlesIn(legal("r3k2r/8/8/8/6R1/8/8/4K3 b kq - 0 1")) == "e8c8");
    // An attacked b1 or b8 is still fine.
    CHECK(castlesIn(legal("4k3/8/8/1r6/8/8/8/R3K2R w KQ - 0 1")) == "e1c1 e1g1");
    CHECK(castlesIn(legal("r3k2r/8/8/8/1R6/8/8/4K3 b kq - 0 1")) == "e8c8 e8g8");
}

TEST_CASE("legal: check is answered by capturing, blocking or moving the king") {
    CHECK(text(legal("k3r3/8/8/1B6/8/8/3P4/4K3 w - - 0 1")) == "b5e8 b5e2 e1d1 e1f1 e1f2");
    CHECK(text(legal("4k3/3p4/8/8/1b6/8/8/K3R3 b - - 0 1")) == "b4e1 b4e7 e8f7 e8d8 e8f8");
    // A knight cannot be blocked.
    CHECK(text(legal("k7/8/8/8/8/3n4/2P5/4K3 w - - 0 1")) == "c2d3 e1d1 e1f1 e1d2 e1e2");
    // The king cannot step back along the line of the check, next to the other king, or take a defended piece.
    CHECK(text(legal("k3r3/8/8/8/4K3/8/8/8 w - - 0 1")) == "e4d3 e4f3 e4d4 e4f4 e4d5 e4f5");
    CHECK(text(legal("8/8/4k3/8/4K3/8/8/8 w - - 0 1")) == "e4d3 e4e3 e4f3 e4d4 e4f4");
    CHECK(text(legal("k3r3/8/8/8/8/8/4q3/4K3 w - - 0 1")) == "");  // checkmate
    CHECK(text(legal("k7/8/8/8/8/1q6/8/K7 w - - 0 1")) == "");      // stalemate
    // En passant can capture the checking pawn.
    CHECK(text(legal("k7/8/8/3pP3/4K3/8/8/8 w - d6 0 2")) == "e5d6ep e4d5 e4d3 e4e3 e4f3 e4d4 e4f4 e4f5");
    CHECK(text(legal("8/8/8/4k3/3Pp3/8/8/K7 b - d3 0 2")) == "e4d3ep e5d4 e5f4 e5d5 e5f5 e5d6 e5e6 e5f6");
}

TEST_CASE("legal: only the king moves in double check") {
    // The queen could capture or block one checker, but not both.
    CHECK(text(legal("k3r3/8/8/8/1b6/8/8/3QKN2 w - - 0 1")) == "e1f2");
    CHECK(text(legal("3qkn2/8/8/1B6/8/8/8/K3R3 b - - 0 1")) == "e8f7");
}

TEST_CASE("legal: pinned pieces stay on the line of the pin") {
    // Rook on the file, bishop on its diagonal, knight not at all
    CHECK(text(legal("k3r3/8/8/b7/4R2b/6B1/3N4/4K3 w - - 0 1")) ==
          "g3h4 e4e8 g3f2 e4e2 e4e3 e4e5 e4e6 e4e7 e1d1 e1f1 e1e2 e1f2");
    CHECK(text(legal("4k3/3n4/6b1/4r2B/B7/8/8/K3R3 b - - 0 1")) ==
          "g6h5 e5e1 g6f7 e5e2 e5e3 e5e4 e5e6 e5e7 e8e7 e8f7 e8d8 e8f8");
    // A pawn pinned on the file can only push; one pinned on a diagonal can only take the pinning piece.
    CHECK(text(legal("k3r3/8/8/8/8/2b2p2/3PP3/4K3 w - - 0 1")) == "d2c3 e2e3 e2e4 e1d1 e1f1 e1f2");
    CHECK(text(legal("4k3/3pp3/2B2P2/8/8/8/8/K3R3 b - - 0 1")) == "d7c6 e7e5 e7e6 e8f7 e8d8 e8f8");
}

TEST_CASE("legal: en passant that would expose the king") {
    // Both pawns would leave the rank between king and rook.
    CHECK(text(legal("8/8/8/K2pP2r/8/8/8/k7 w - d6 0 2")) == "e5e6 a5a4 a5b4 a5b5 a5a6 a5b6");
    CHECK(text(legal("K7/8/8/8/k2Pp2R/8/8/8 b - d3 0 2")) == "e4e3 a4a3 a4b3 a4b4 a4a5 a4b5");
    // Two pawns could capture, but the one on the c file is pinned.
    CHECK(text(legal("4k3/b7/8/2PpP3/8/8/8/6K1 w - d6 0 2")) == "e5d6ep e5e6 g1f1 g1h1 g1f2 g1g2 g1h2");
    CHECK(text(legal("6k1/8/8/8/2pPp3/8/B7/4K3 b - d3 0 2")) == "e4d3ep e4e3 g8f7 g8g7 g8h7 g8f8 g8h8");
}

// The moves as numbers, lowest first, so that two lists can be compared whatever their order.
static std::vector<int> sorted(const MoveList& list) {
    std::vector<int> result;
    for (int i = 0; i < list.size; ++i) result.push_back(list.moves[i].raw);
    std::sort(result.begin(), result.end());
    return result;
}

TEST_CASE("random games: noisy and quiet moves never overlap, and together are all moves") {
    playRandomGames([](const Position&, Move, const Position& pos) {
        CAPTURE(pos.toFen());
        const std::vector<int> all = sorted(generated(pos, Gen::All));
        const std::vector<int> noisy = sorted(generated(pos, Gen::Noisy)), quiet = sorted(generated(pos, Gen::Quiet));
        std::vector<int> both;
        std::merge(noisy.begin(), noisy.end(), quiet.begin(), quiet.end(), std::back_inserter(both));
        CHECK(both == all);
        CHECK(std::adjacent_find(both.begin(), both.end()) == both.end());  // no move twice
        CHECK(std::all_of(noisy.begin(), noisy.end(), [&](int raw) { return isNoisy(pos, {std::uint16_t(raw)}); }));
        CHECK(std::none_of(quiet.begin(), quiet.end(), [&](int raw) { return isNoisy(pos, {std::uint16_t(raw)}); }));
    });
}

TEST_CASE("random games: swapping the colours gives the same moves, flipped top to bottom") {
    playRandomGames([](const Position&, Move, const Position& pos) {
        CAPTURE(pos.toFen());
        const Position swapped = swapColors(pos);
        for (Gen kind : {Gen::All, Gen::Noisy, Gen::Quiet}) {
            MoveList flipped = generated(swapped, kind);
            for (int i = 0; i < flipped.size; ++i) flipped.moves[i].raw ^= 56 | 56 << 6;
            CHECK(sorted(flipped) == sorted(generated(pos, kind)));
        }
        MoveList legalMoves, legalSwapped;
        generateLegal(pos, legalMoves);
        generateLegal(swapped, legalSwapped);
        CHECK(legalMoves.size == legalSwapped.size);
    });
}

TEST_SUITE_END();
