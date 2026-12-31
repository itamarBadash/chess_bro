#include "random_games.h"

#include <doctest/doctest.h>

#include <array>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <type_traits>

using namespace cb;

TEST_SUITE_BEGIN("position");

static_assert(sizeof(Position) == 144);
static_assert(std::is_trivially_copyable_v<Position>);

// "a1 c3" -> those two squares.
static Bitboard squares(std::string_view names) {
    Bitboard result = 0;
    for (std::size_t i = 0; i < names.size(); i += 3)
        result |= Bitboard{1} << ((names[i + 1] - '1') * 8 + (names[i] - 'a'));
    return result;
}

static Square at(std::string_view name) { return lowestSquare(squares(name)); }

static Position fromFen(std::string_view fen) {
    std::string error;
    const auto pos = Position::fromFen(fen, error);
    REQUIRE_MESSAGE(pos.has_value(), fen, ": ", error);
    return *pos;
}

TEST_CASE("start position: every piece, right and counter") {
    const Position pos = Position::start();

    CHECK(pos.pieces(White, Pawn) == squares("a2 b2 c2 d2 e2 f2 g2 h2"));
    CHECK(pos.pieces(White, Knight) == squares("b1 g1"));
    CHECK(pos.pieces(White, Bishop) == squares("c1 f1"));
    CHECK(pos.pieces(White, Rook) == squares("a1 h1"));
    CHECK(pos.pieces(White, Queen) == squares("d1"));
    CHECK(pos.pieces(White, King) == squares("e1"));
    CHECK(pos.pieces(Black, Pawn) == squares("a7 b7 c7 d7 e7 f7 g7 h7"));
    CHECK(pos.pieces(Black, Knight) == squares("b8 g8"));
    CHECK(pos.pieces(Black, Bishop) == squares("c8 f8"));
    CHECK(pos.pieces(Black, Rook) == squares("a8 h8"));
    CHECK(pos.pieces(Black, Queen) == squares("d8"));
    CHECK(pos.pieces(Black, King) == squares("e8"));
    CHECK(pos.pieces(White) == 0x000000000000FFFF);
    CHECK(pos.pieces(Black) == 0xFFFF000000000000);
    CHECK(pos.occupied() == 0xFFFF00000000FFFF);
    CHECK(pos.king(White) == at("e1"));
    CHECK(pos.king(Black) == at("e8"));

    constexpr PieceType BackRank[8] = {Rook, Knight, Bishop, Queen, King, Bishop, Knight, Rook};
    for (Square s = 0; s < 64; ++s) {
        CAPTURE(s);
        Piece expected = NoPiece;
        if (s < 8) expected = makePiece(White, BackRank[s]);
        else if (s < 16) expected = makePiece(White, Pawn);
        else if (s >= 56) expected = makePiece(Black, BackRank[s - 56]);
        else if (s >= 48) expected = makePiece(Black, Pawn);
        CHECK(pos.pieceOn(s) == expected);
    }

    CHECK(pos.sideToMove() == White);
    CHECK(pos.castling() == 15);
    CHECK(pos.epSquare() == NoSquare);
    CHECK(pos.halfmove() == 0);
    CHECK(pos.toFen() == "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
}

TEST_CASE("FEN round trip") {
    // The bench positions, which include the perft positions
    for (const char* fen : {
             "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
             "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
             "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
             "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
             "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
             "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",
             "r1bqkbnr/pppp1ppp/2n5/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R b KQkq - 3 3",
             "rnbqkb1r/pp2pppp/3p1n2/8/3NP3/2N5/PPP2PPP/R1BQKB1R b KQkq - 2 5",
             "4rrk1/pp3ppp/2p5/3q4/3P4/2P2Q2/PP3PPP/4RRK1 w - - 0 20",
             "2rq1rk1/pb1nbppp/1p2pn2/2pp4/2PP4/1PN1PN2/PB2BPPP/2RQ1RK1 w - - 0 11",
             "8/8/4kpp1/3p4/3P1PP1/4K3/8/8 w - - 0 40",
             "8/5k2/3p4/1p1Pp3/pP2Pp2/P4P2/8/6K1 b - - 0 1",
             "8/8/8/4k3/8/8/4P3/4K3 w - - 0 1",
             "3r2k1/pp3pp1/2p1n2p/4P3/1P3P2/P3B1P1/6KP/3R4 w - - 0 28",
         })
        CHECK(fromFen(fen).toFen() == fen);

    const Position pos = fromFen("4k2r/8/8/8/8/8/8/R3K3 b Qk - 37 419");
    CHECK(pos.sideToMove() == Black);
    CHECK(pos.castling() == (2 | 4));
    CHECK(pos.halfmove() == 37);
    CHECK(pos.toFen() == "4k2r/8/8/8/8/8/8/R3K3 b Qk - 37 419");
}

// The keys in the order the design lists them, made here a second time
struct Keys {
    std::uint64_t piece[12][64], castling[16], epFile[8], blackToMove;

    Keys() {
        SplitMix64 random{0x63686573735F6272};
        for (auto& squareKeys : piece)
            for (auto& key : squareKeys) key = random.next();
        for (auto& key : castling) key = random.next();
        for (auto& key : epFile) key = random.next();
        blackToMove = random.next();
    }

    std::uint64_t of(const Position& pos) const {
        std::uint64_t key = castling[pos.castling()];
        for (Square s = 0; s < 64; ++s)
            if (pos.pieceOn(s) != NoPiece) key ^= piece[pos.pieceOn(s)][s];
        if (pos.epSquare() != NoSquare) key ^= epFile[pos.epSquare() % 8];
        return pos.sideToMove() == Black ? key ^ blackToMove : key;
    }
};

TEST_CASE("fingerprint of a FEN is the XOR of the keys for what is in it") {
    const Keys keys;
    const auto& [piece, castling, epFile, blackToMove] = keys;
    const std::uint64_t kings = piece[King][at("e1")] ^ piece[6 + King][at("e8")];
    CHECK(fromFen("4k3/8/8/8/8/8/8/4K3 w - - 0 1").key() == (kings ^ castling[0]));
    CHECK(fromFen("4k3/8/8/8/8/8/8/4K3 b - - 0 1").key() == (kings ^ castling[0] ^ blackToMove));
    CHECK(fromFen("4k3/8/8/8/8/8/8/4K3 w - - 50 90").key() == (kings ^ castling[0]));
    CHECK(fromFen("4k2r/8/8/8/8/8/8/R3K3 w Qk - 0 1").key() ==
          (kings ^ piece[Rook][at("a1")] ^ piece[6 + Rook][at("h8")] ^ castling[6]));

    const std::uint64_t pawns = kings ^ piece[Pawn][at("e5")] ^ piece[6 + Pawn][at("d5")] ^ castling[0];
    CHECK(fromFen("4k3/8/8/3pP3/8/8/8/4K3 w - - 0 2").key() == pawns);
    CHECK(fromFen("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 2").key() == (pawns ^ epFile[3]));

    // Every piece on every square: a rank full of one piece, with the kings two and four ranks further on. The other
    // side is to move, so it may be in check.
    for (int i : {0, 1, 2, 3, 4, 6, 7, 8, 9, 10})
        for (int rank = 0; rank < 8; ++rank)
            for (std::size_t file = 0; file < 8; ++file) {
                const Piece p = Piece(i);
                if (typeOf(p) == Pawn && (rank == 0 || rank == 7)) continue;
                std::string ranks[8];
                for (std::string& text : ranks) text = "11111111";
                ranks[rank] = std::string(8, "PNBRQKpnbrqk"[p]);
                ranks[(rank + 2) % 8][file] = 'K';
                ranks[(rank + 4) % 8][file] = 'k';
                std::string fen = ranks[7];
                for (int r = 6; r >= 0; --r) fen += '/' + ranks[r];
                const Position pos = fromFen(fen + (colorOf(p) == White ? " b" : " w") + " - - 0 1");
                CAPTURE(fen);
                CHECK(pos.key() == keys.of(pos));
            }
    // En passant on every file
    for (Square target = 40; target < 48; ++target) {
        std::string rank = "11111111";
        rank[std::size_t(target - 40)] = 'p';
        rank[std::size_t(target - 40) ^ 1] = 'P';
        const std::string square = {char('a' + target - 40), '6'};
        const Position pos = fromFen("4k3/8/8/" + rank + "/8/8/8/4K3 w - " + square + " 0 1");
        CHECK(pos.epSquare() == target);
        CHECK(pos.key() == keys.of(pos));
    }
}

static Bitboard attackedBy(const Position& pos, Color by) {
    Bitboard result = 0;
    for (Square s = 0; s < 64; ++s)
        if (pos.isAttacked(s, by)) result |= bit(s);
    return result;
}

TEST_CASE("isAttacked for each piece type, both colours, blocked and open") {
    const Bitboard whiteKing = squares("g1 g2 h2"), blackKing = squares("g8 g7 h7");
    const Bitboard knight = squares("b3 b5 c2 c6 e2 e6 f3 f5");
    const Bitboard bishop = squares("a1 b2 c3 e5 f6 g7 h8 a7 b6 c5 e3 f2 g1");
    const Bitboard rook = squares("d1 d2 d3 d5 d6 d7 d8 a4 b4 c4 e4 f4 g4 h4");

    // Only the kings: h1 and h8
    CHECK(attackedBy(fromFen("7k/8/8/8/8/8/8/7K w - - 0 1"), White) == whiteKing);
    CHECK(attackedBy(fromFen("7k/8/8/8/8/8/8/7K w - - 0 1"), Black) == blackKing);

    // One more piece on d4. Side to move is chosen so that no king could be captured.
    CHECK(attackedBy(fromFen("7k/8/8/8/3P4/8/8/7K w - - 0 1"), White) == (whiteKing | squares("c5 e5")));
    CHECK(attackedBy(fromFen("7k/8/8/8/3p4/8/8/7K w - - 0 1"), Black) == (blackKing | squares("c3 e3")));
    CHECK(attackedBy(fromFen("7k/8/8/8/3N4/8/8/7K w - - 0 1"), White) == (whiteKing | knight));
    CHECK(attackedBy(fromFen("7k/8/8/8/3n4/8/8/7K w - - 0 1"), Black) == (blackKing | knight));
    CHECK(attackedBy(fromFen("7k/8/8/8/3B4/8/8/7K b - - 0 1"), White) == (whiteKing | bishop));
    CHECK(attackedBy(fromFen("7k/8/8/8/3b4/8/8/7K w - - 0 1"), Black) == (blackKing | bishop));
    CHECK(attackedBy(fromFen("7k/8/8/8/3R4/8/8/7K w - - 0 1"), White) == (whiteKing | rook));
    CHECK(attackedBy(fromFen("7k/8/8/8/3r4/8/8/7K w - - 0 1"), Black) == (blackKing | rook));
    CHECK(attackedBy(fromFen("7k/8/8/8/3Q4/8/8/7K b - - 0 1"), White) == (whiteKing | bishop | rook));
    CHECK(attackedBy(fromFen("7k/8/8/8/3q4/8/8/7K w - - 0 1"), Black) == (blackKing | bishop | rook));

    // Black knights on d6 and f6 block one line of each kind. The knights themselves are attacked.
    CHECK(attackedBy(fromFen("7k/8/3n1n2/8/3Q4/8/8/7K w - - 0 1"), White) ==
          (whiteKing | (bishop ^ squares("g7 h8")) | (rook ^ squares("d7 d8"))));
    CHECK(attackedBy(fromFen("7k/8/3n1n2/8/3R4/8/8/7K w - - 0 1"), White) == (whiteKing | (rook ^ squares("d7 d8"))));
    CHECK(attackedBy(fromFen("7k/8/3n1n2/8/3B4/8/8/7K w - - 0 1"), White) ==
          (whiteKing | (bishop ^ squares("g7 h8"))));
}

TEST_CASE("attackersTo finds both colours and uses the given occupied squares") {
    // On d5. The bishops and the queen stand behind the c4 pawn, the e6 king and the d7 rook.
    const Position pos = fromFen("3q4/3r1b2/2p1kn2/8/2P5/1BN5/8/3R2K1 w - - 0 1");
    const Bitboard direct = squares("c4 c3 d1 c6 e6 f6 d7");
    CHECK(pos.attackersTo(at("d5"), pos.occupied()) == direct);
    CHECK(pos.attackersTo(at("d5"), pos.occupied() ^ squares("c4")) == (direct | squares("b3")));
    CHECK(pos.attackersTo(at("d5"), pos.occupied() ^ squares("d7")) == (direct | squares("d8")));
    CHECK(pos.attackersTo(at("d5"), pos.occupied() ^ squares("e6")) == (direct | squares("f7")));
}

TEST_CASE("inCheck for each piece type, both colours, blocked and open") {
    struct Case {
        std::string fen;
        bool check;
    };
    for (const auto& [fen, check] : {
             Case{"4k3/8/8/8/8/8/8/4K3 w - - 0 1", false},
             Case{"4k3/8/8/8/8/8/8/4K3 b - - 0 1", false},
             // Pawn: from in front of the king only
             Case{"4k3/8/8/8/8/8/3p4/4K3 w - - 0 1", true},
             Case{"4k3/8/8/8/8/8/5p2/4K3 w - - 0 1", true},
             Case{"4k3/8/8/8/8/8/4p3/4K3 w - - 0 1", false},
             Case{"4k3/8/8/8/8/4K3/3p4/8 w - - 0 1", false},
             Case{"4k3/3P4/8/8/8/8/8/4K3 b - - 0 1", true},
             Case{"4k3/5P2/8/8/8/8/8/4K3 b - - 0 1", true},
             Case{"4k3/4P3/8/8/8/8/8/4K3 b - - 0 1", false},
             Case{"8/3P4/4k3/8/8/8/8/4K3 b - - 0 1", false},
             // Knight: cannot be blocked
             Case{"4k3/8/8/8/8/3n4/3PP3/3QK3 w - - 0 1", true},
             Case{"3qk3/3pp3/3N4/8/8/8/8/4K3 b - - 0 1", true},
             Case{"4k3/8/8/8/8/4n3/8/4K3 w - - 0 1", false},
             // Bishop
             Case{"4k3/8/8/8/7b/8/8/4K3 w - - 0 1", true},
             Case{"4k3/8/8/8/7b/8/5P2/4K3 w - - 0 1", false},
             Case{"4k3/8/8/7B/8/8/8/4K3 b - - 0 1", true},
             Case{"4k3/5p2/8/7B/8/8/8/4K3 b - - 0 1", false},
             // Rook
             Case{"4k3/8/8/8/8/8/8/r3K3 w - - 0 1", true},
             Case{"4k3/8/8/8/8/8/8/r2QK3 w - - 0 1", false},
             Case{"R3k3/8/8/8/8/8/8/4K3 b - - 0 1", true},
             Case{"R2qk3/8/8/8/8/8/8/4K3 b - - 0 1", false},
             // Queen, along a file and a diagonal
             Case{"k3q3/8/8/8/8/8/8/4K3 w - - 0 1", true},
             Case{"k3q3/8/8/8/8/8/4P3/4K3 w - - 0 1", false},
             Case{"k7/8/8/q7/8/8/8/4K3 w - - 0 1", true},
             Case{"k7/8/8/q7/8/8/3P4/4K3 w - - 0 1", false},
             Case{"4k3/8/8/8/8/8/8/K3Q3 b - - 0 1", true},
             Case{"4k3/8/8/8/Q7/8/8/K7 b - - 0 1", true},
             Case{"4k3/3p4/8/8/Q7/8/8/K7 b - - 0 1", false},
             // One's own pieces never give check
             Case{"4k3/8/8/8/8/3N4/3P1P2/R3K2R w - - 0 1", false},
             Case{"r3k2r/3p1p2/3n4/8/8/8/8/4K3 b - - 0 1", false},
         }) {
        CAPTURE(fen);
        CHECK(fromFen(fen).inCheck() == check);
    }
}

// The message for a FEN that must be rejected, or "accepted".
static std::string problemWith(std::string_view fen) {
    std::string error;
    return Position::fromFen(fen, error) ? "accepted" : error;
}

TEST_CASE("FEN rule 1: 4 to 6 fields") {
    const std::string rule = "FEN must have 4 to 6 fields";
    CHECK(problemWith("") == rule);
    CHECK(problemWith("   ") == rule);
    CHECK(problemWith("nonsense") == rule);
    CHECK(problemWith("4k3/8/8/8/8/8/8/4K3 w -") == rule);
    CHECK(problemWith("4k3/8/8/8/8/8/8/4K3 w -  ") == rule);
    CHECK(problemWith("4k3/8/8/8/8/8/8/4K3\tw\t-\t-") == rule);
    CHECK(problemWith("4k3/8/8/8/8/8/8/4K3 w - - 0 1 x") == rule);

    CHECK(fromFen("4k3/8/8/8/8/8/8/4K3 w - -").toFen() == "4k3/8/8/8/8/8/8/4K3 w - - 0 1");
    CHECK(fromFen("4k3/8/8/8/8/8/8/4K3 w - - 7").toFen() == "4k3/8/8/8/8/8/8/4K3 w - - 7 1");
    CHECK(fromFen("  4k3/8/8/8/8/8/8/4K3   w - -  7 9  ").toFen() == "4k3/8/8/8/8/8/8/4K3 w - - 7 9");
}

TEST_CASE("FEN rule 2: the board") {
    const std::string rule = "board must have 8 ranks of exactly 8 squares, using only PNBRQKpnbrqk1-8";
    for (const std::string& board : {
             std::string("8/8/8/8/8/8/8"),            // 7 ranks
             std::string("4k3/8/8/8/8/8/4K3"),        // 7 ranks, with kings
             std::string("4k3/8/8/8/8/8/8/4K3/8"),    // 9 ranks
             std::string("4k3/8/8/8/8/8/8/4K3/"),     // nothing after the last slash
             std::string("/4k3/8/8/8/8/8/8/4K3"),     // nothing before the first slash
             std::string("4k3/8/8//8/8/8/8/4K3"),     // an empty rank
             std::string("4k2/8/8/8/8/8/8/4K3"),      // 7 squares, first rank
             std::string("4k3/8/8/7/8/8/8/4K3"),      // 7 squares, middle rank
             std::string("4k3/8/8/8/8/8/8/4K2"),      // 7 squares, last rank
             std::string("4k4/8/8/8/8/8/8/4K3"),      // 9 squares, ending in a number
             std::string("4k3/8/8/18/8/8/8/4K3"),     // 9 squares, ending in 8
             std::string("4k3/8/8/8p/8/8/8/4K3"),     // 9 squares, ending in a piece
             std::string("4k3/8/8/8/8/8/8/4K3p"),     // 9 squares, last rank
             std::string("4k3/8/8/9/8/8/8/4K3"),      // 9 is not allowed
             std::string("4k3/8/8/08/8/8/8/4K3"),     // nor is 0
             std::string("4k3/8/8/x7/8/8/8/4K3"),     // unknown letter
             std::string("4k3/8/8/7\xff/8/8/8/4K3"),  // odd bytes
             std::string("4k3/8/8/7") + '\0' + "/8/8/8/4K3",
             std::string(100000, '8'),
             std::string(100000, 'p'),
             std::string(100000, '/'),
         }) {
        CAPTURE(board.substr(0, 40));
        CHECK(problemWith(board + " w - - 0 1") == rule);
    }
    CHECK(problemWith("this is not a FEN") == rule);

    CHECK(fromFen("4k3/8/8/44/11111111/8/8/4K3 w - - 0 1").toFen() == "4k3/8/8/8/8/8/8/4K3 w - - 0 1");
}

TEST_CASE("FEN rule 3: kings, and pawns on the end ranks") {
    const std::string kings = "each side must have exactly one king", pawns = "no pawn may be on rank 1 or 8";
    CHECK(problemWith("8/8/8/8/8/8/8/8 w - - 0 1") == kings);
    CHECK(problemWith("4k3/8/8/8/8/8/8/8 w - - 0 1") == kings);
    CHECK(problemWith("8/8/8/8/8/8/8/4K3 w - - 0 1") == kings);
    CHECK(problemWith("4k3/8/8/8/8/8/8/K3K3 w - - 0 1") == kings);
    CHECK(problemWith("k3k3/8/8/8/8/8/8/4K3 w - - 0 1") == kings);

    CHECK(problemWith("4k3/8/8/8/8/8/8/P3K3 w - - 0 1") == pawns);
    CHECK(problemWith("4k3/8/8/8/8/8/8/4K2p w - - 0 1") == pawns);
    CHECK(problemWith("P3k3/8/8/8/8/8/8/4K3 w - - 0 1") == pawns);
    CHECK(problemWith("4k2p/8/8/8/8/8/8/4K3 w - - 0 1") == pawns);
    CHECK(problemWith("4k3/P6P/p6p/8/8/P6P/p6p/4K3 w - - 0 1") == "accepted");
}

TEST_CASE("FEN rule 4: pawns and promoted pieces") {
    const std::string rule = "a side may have at most 8 pawns and promoted pieces together";
    // White's pieces, then the same for Black. King on e1 or e8, and nothing gives check.
    struct Case {
        const char *rank3, *rank2, *rank1;
        bool accepted;
    };
    for (const auto& [rank3, rank2, rank1, accepted] : {
             Case{"8", "PPPPPPPP", "RNBQKBNR", true},
             Case{"P7", "PPPPPPPP", "4K3", false},
             // 8 pawns and one piece too many of each type
             Case{"N7", "PPPPPPPP", "1N2K1N1", false},
             Case{"B7", "PPPPPPPP", "2B1KB2", false},
             Case{"R7", "PPPPPPPP", "R3K2R", false},
             Case{"Q7", "PPPPPPPP", "3QK3", false},
             // The same with 7 pawns
             Case{"N7", "1PPPPPPP", "1N2K1N1", true},
             Case{"B7", "1PPPPPPP", "2B1KB2", true},
             Case{"R7", "1PPPPPPP", "R3K2R", true},
             Case{"Q7", "1PPPPPPP", "3QK3", true},
             // 7 pawns and two extra pieces of different types
             Case{"QR6", "1PPPPPPP", "R2QK2R", false},
             Case{"NB6", "1PPPPPPP", "RNBQKBNR", false},
             // No pawns: 8 extra pieces are allowed, 9 are not
             Case{"8", "QQQQQQQQ", "3QK3", true},
             Case{"Q7", "QQQQQQQQ", "3QK3", false},
             Case{"NN6", "NNNNNNNN", "4K3", true},
             Case{"NNN5", "NNNNNNNN", "4K3", false},
         }) {
        const std::string expected = accepted ? "accepted" : rule;
        std::string white = std::string(rank3) + '/' + rank2 + '/' + rank1;
        std::string black = std::string(rank1) + '/' + rank2 + '/' + rank3;
        for (char& c : black)
            if (c >= 'A') c = char(c - 'A' + 'a');
        CAPTURE(white);
        CHECK(problemWith("7k/pppppppp/8/8/8/" + white + " b - - 0 1") == expected);
        CHECK(problemWith(black + "/8/8/8/PPPPPPPP/7K w - - 0 1") == expected);
    }
}

TEST_CASE("FEN rule 5: side to move") {
    const std::string side = "side to move must be w or b", check = "the side that is not to move must not be in check";
    for (const char* text : {"W", "B", "x", "-", "ww", "wb", "white"}) {
        CAPTURE(text);
        CHECK(problemWith(std::string("4k3/8/8/8/8/8/8/4K3 ") + text + " - - 0 1") == side);
    }
    CHECK(problemWith("4k3/8/8/8/8/8/8/K3R3 w - - 0 1") == check);
    CHECK(problemWith("4k3/8/8/8/8/8/8/K3R3 b - - 0 1") == "accepted");
    CHECK(problemWith("k3r3/8/8/8/8/8/8/4K3 b - - 0 1") == check);
    CHECK(problemWith("k3r3/8/8/8/8/8/8/4K3 w - - 0 1") == "accepted");
    CHECK(problemWith("8/8/8/3kK3/8/8/8/8 w - - 0 1") == check);
}

TEST_CASE("FEN rule 6: castling") {
    const std::string rule = "castling must be - or distinct letters from KQkq, each with its king and rook at home";
    auto withRights = [](std::string_view board, std::string_view rights) {
        return std::string(board) + " w " + std::string(rights) + " - 0 1";
    };
    constexpr const char* All = "r3k2r/8/8/8/8/8/8/R3K2R";

    CHECK(fromFen(withRights(All, "-")).castling() == 0);
    CHECK(fromFen(withRights(All, "K")).castling() == 1);
    CHECK(fromFen(withRights(All, "Q")).castling() == 2);
    CHECK(fromFen(withRights(All, "k")).castling() == 4);
    CHECK(fromFen(withRights(All, "q")).castling() == 8);
    CHECK(fromFen(withRights(All, "KQkq")).castling() == 15);
    CHECK(fromFen(withRights(All, "qkQK")).toFen() == withRights(All, "KQkq"));
    CHECK(fromFen(withRights(All, "K")).toFen() == withRights(All, "K"));
    CHECK(fromFen(withRights(All, "q")).toFen() == withRights(All, "q"));

    for (const char* rights : {"KK", "qq", "KQkqK", "x", "KX", "-K", "K-", "--", "0"}) {
        CAPTURE(rights);
        CHECK(problemWith(withRights(All, rights)) == rule);
    }

    struct Case {
        std::string board;
        const char* allowed;  // the other letters must be rejected
    };
    for (const auto& [board, allowed] : {
             Case{"r3k2r/8/8/8/8/8/8/R3K3", "Qkq"},   // one rook missing
             Case{"r3k2r/8/8/8/8/8/8/4K2R", "Kkq"},
             Case{"r3k3/8/8/8/8/8/8/R3K2R", "KQq"},
             Case{"4k2r/8/8/8/8/8/8/R3K2R", "KQk"},
             Case{"r3k2r/8/8/8/8/8/8/R2K3R", "kq"},   // king not at home
             Case{"r4k1r/8/8/8/8/8/8/R3K2R", "KQ"},
             Case{"r3k2r/8/8/8/8/8/8/r3K2R", "Kkq"},  // the enemy's rook, or another piece
             Case{"r3k2R/8/8/8/8/8/8/R3K2R", "KQq"},
             Case{"r3k2r/8/8/8/8/8/8/R3K2N", "Qkq"},
             Case{"R3K2R/8/8/8/8/8/8/r3k2r", ""},     // everything on the wrong side
         })
        for (char right : std::string_view("KQkq")) {
            CAPTURE(board);
            CAPTURE(right);
            // Some of these boards have the king of one side in check, so pick the side that may move.
            const std::string rest = std::string(1, right) + " - 0 1";
            std::string result = problemWith(std::string(board) + " w " + rest);
            if (result == "the side that is not to move must not be in check")
                result = problemWith(std::string(board) + " b " + rest);
            CHECK(result == (std::string_view(allowed).find(right) != std::string_view::npos ? "accepted" : rule));
        }
}

TEST_CASE("FEN rule 7: en passant") {
    const std::string rule =
        "en passant must be - or the empty square behind an enemy pawn that has just moved two squares";
    // Every file and both colours are accepted. No capture is possible, so nothing is stored.
    for (char file = 'a'; file <= 'h'; ++file) {
        CAPTURE(file);
        CHECK(fromFen(std::string("4k3/8/8/pppppppp/8/8/8/4K3 w - ") + file + "6 0 1").epSquare() == NoSquare);
        CHECK(fromFen(std::string("4k3/8/8/8/PPPPPPPP/8/8/4K3 b - ") + file + "3 0 1").epSquare() == NoSquare);
    }

    for (const char* text : {"--", "e", "6", "e66", "e6-", "E6", "`6", "i6", "e9", "e0", "e3", "e5", "e7", "6e", "x"}) {
        CAPTURE(text);
        CHECK(problemWith(std::string("4k3/8/8/pppppppp/8/8/8/4K3 w - ") + text + " 0 1") == rule);
    }
    for (const char* text : {"e6", "e2", "e4", "`3", "i3", "e33"}) {
        CAPTURE(text);
        CHECK(problemWith(std::string("4k3/8/8/8/PPPPPPPP/8/8/4K3 b - ") + text + " 0 1") == rule);
    }

    // Files just outside the board. Counting squares on from h or back from a leads to a square on another rank, and
    // here that one has the right pawn in front of it.
    CHECK(problemWith("4k3/8/p7/8/8/8/8/4K3 w - i6 0 1") == rule);
    CHECK(problemWith("4k3/8/8/8/7p/8/8/4K3 w - `6 0 1") == rule);
    CHECK(problemWith("4k3/8/8/P7/8/8/8/4K3 b - i3 0 1") == rule);
    CHECK(problemWith("4k3/8/8/8/8/7P/8/4K3 b - `3 0 1") == rule);
    // Only the rank is wrong: the pawn and the empty squares are where they should be, as far as they are on the board.
    // Not here: rank 2 for White and 7 for Black. Their pawn would be on rank 1 or 8, which rule 3 forbids.
    CHECK(problemWith("4k3/8/8/8/8/8/8/4K3 w - a0 0 1") == rule);
    CHECK(problemWith("4k3/8/8/8/8/8/8/4K3 w - a1 0 1") == rule);
    CHECK(problemWith("4k3/8/8/8/8/8/p7/4K3 w - a3 0 1") == rule);
    CHECK(problemWith("4k3/8/8/8/8/p7/8/4K3 w - a4 0 1") == rule);
    CHECK(problemWith("4k3/8/8/8/p7/8/8/4K3 w - a5 0 1") == rule);
    CHECK(problemWith("4k3/8/p7/8/8/8/8/4K3 w - a7 0 1") == rule);
    CHECK(problemWith("4k3/p7/8/8/8/8/8/4K3 w - a8 0 1") == rule);
    CHECK(problemWith("4k3/8/8/8/8/8/8/4K3 w - a9 0 1") == rule);
    CHECK(problemWith("4k3/8/8/8/8/8/8/4K3 b - a0 0 1") == rule);
    CHECK(problemWith("4k3/8/8/8/8/8/P7/4K3 b - a1 0 1") == rule);
    CHECK(problemWith("4k3/8/8/8/8/P7/8/4K3 b - a2 0 1") == rule);
    CHECK(problemWith("4k3/8/8/P7/8/8/8/4K3 b - a4 0 1") == rule);
    CHECK(problemWith("4k3/8/P7/8/8/8/8/4K3 b - a5 0 1") == rule);
    CHECK(problemWith("4k3/P7/8/8/8/8/8/4K3 b - a6 0 1") == rule);
    CHECK(problemWith("4k3/8/8/8/8/8/8/4K3 b - a8 0 1") == rule);
    CHECK(problemWith("4k3/8/8/8/8/8/8/4K3 b - a9 0 1") == rule);
    // One character, at the end of a text that goes on: the 6 is not part of the FEN.
    const std::string_view longer = "4k3/8/8/pppppppp/8/8/8/4K3 w - e6";
    CHECK(problemWith(longer.substr(0, longer.size() - 1)) == rule);

    // White to move, d6. The square itself is taken, the pawn is missing or wrong, the square behind is taken.
    CHECK(problemWith("4k3/8/3n4/3pP3/8/8/8/4K3 w - d6 0 1") == rule);
    CHECK(problemWith("4k3/8/8/4P3/8/8/8/4K3 w - d6 0 1") == rule);
    CHECK(problemWith("4k3/8/8/3PP3/8/8/8/4K3 w - d6 0 1") == rule);
    CHECK(problemWith("4k3/8/8/3nP3/8/8/8/4K3 w - d6 0 1") == rule);
    CHECK(problemWith("4k3/3p4/8/3pP3/8/8/8/4K3 w - d6 0 1") == rule);
    // Black to move, d3
    CHECK(problemWith("4k3/8/8/8/3Pp3/3N4/8/4K3 b - d3 0 1") == rule);
    CHECK(problemWith("4k3/8/8/8/4p3/8/8/4K3 b - d3 0 1") == rule);
    CHECK(problemWith("4k3/8/8/8/3pp3/8/8/4K3 b - d3 0 1") == rule);
    CHECK(problemWith("4k3/8/8/8/3Np3/8/8/4K3 b - d3 0 1") == rule);
    CHECK(problemWith("4k3/8/8/8/3Pp3/8/3P4/4K3 b - d3 0 1") == rule);
}

TEST_CASE("FEN rule 8: counters") {
    const std::string half = "halfmove clock must be a whole number from 0 to 1000";
    const std::string number = "move number must be a whole number from 1 to 10000";
    const std::string board = "4k3/8/8/8/8/8/8/4K3 w - - ";

    for (const char* text : {"0 1", "1 1", "1000 1", "0 10000"}) CHECK(fromFen(board + text).toFen() == board + text);

    const std::string tooLong(100000, '9');
    for (const std::string& text : {std::string("1001"), std::string("-1"), std::string("-0"), std::string("+1"),
                                    std::string("x"), std::string("-"), std::string("5x"), std::string("1.5"),
                                    std::string("65536"), std::string("4294967296"),
                                    std::string("18446744073709551616"), tooLong}) {
        CAPTURE(text.substr(0, 40));
        CHECK(problemWith(board + text) == half);
        CHECK(problemWith(board + text + " 1") == half);
    }
    for (const std::string& text : {std::string("0"), std::string("10001"), std::string("-1"), std::string("+1"),
                                    std::string("x"), std::string("1x"), std::string("65537"),
                                    std::string("4294967297"), std::string("18446744073709551617"), tooLong}) {
        CAPTURE(text.substr(0, 40));
        CHECK(problemWith(board + "0 " + text) == number);
    }
}

TEST_CASE("damaged FENs never crash, and accepted ones survive a round trip") {
    SplitMix64 random{1};
    int accepted = 0;
    for (int i = 0; i < 20000; ++i) {
        std::string fen = i % 2 ? "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1"
                                : "4k3/8/8/3pP3/8/8/8/4K3 w - d6 12 34";
        for (std::uint64_t changes = 1 + random.next() % 3; changes > 0; --changes) {
            const std::size_t where = random.next() % fen.size();
            const std::uint64_t kind = random.next() % 3;
            // Half the new characters are ones that a FEN may contain, the rest any byte.
            constexpr std::string_view Usual = "PNBRQKpnbrqk12345678/ wb-acdefgh";
            const std::uint64_t r = random.next();
            const char c = r % 2 ? Usual[r / 2 % Usual.size()] : char(r >> 8);
            if (kind == 0) fen[where] = c;
            else if (kind == 1) fen.insert(where, 1, c);
            else fen.erase(where, 1);
        }
        std::string error;
        const auto pos = Position::fromFen(fen, error);
        CAPTURE(fen);
        REQUIRE(pos.has_value() == error.empty());
        if (!pos) continue;
        ++accepted;
        const Position again = fromFen(pos->toFen());
        REQUIRE(again.toFen() == pos->toFen());
        REQUIRE(again.key() == pos->key());
    }
    CHECK(accepted > 300);
}

TEST_CASE("too little material") {
    struct Case {
        std::string board;
        bool draw;
    };
    for (const auto& [board, draw] : {
             Case{"4k3/8/8/8/8/8/8/4K3", true},
             Case{"4k3/8/8/8/8/8/8/2B1K3", true},
             Case{"2b1k3/8/8/8/8/8/8/4K3", true},
             Case{"4k3/8/8/8/8/8/8/1N2K3", true},
             Case{"1n2k3/8/8/8/8/8/8/4K3", true},
             Case{"4kb2/8/8/8/8/8/8/2B1K3", true},    // one bishop each, both on dark squares
             Case{"2b1k3/8/8/8/8/8/8/4KB2", true},    // both on light squares
             Case{"2b1k3/8/8/8/8/8/8/2B1K3", false},  // opposite colours
             Case{"4kb2/8/8/8/8/8/8/4KB2", false},
             Case{"4k3/8/8/8/8/8/8/2B1K1B1", false},  // two dark bishops, but on one side
             Case{"2b1k1b1/8/8/8/8/8/8/4K3", false},
             Case{"4kb2/8/8/8/8/4B3/8/2B1K3", false},
             Case{"4kb2/8/3b4/8/8/8/8/2B1K3", false},
             Case{"4kb2/8/8/8/8/8/8/1NB1K3", false},
             Case{"1n2k3/8/8/8/8/8/8/2B1K3", false},
             Case{"4k3/8/8/8/8/8/8/1N2K1N1", false},
             Case{"1n2k3/8/8/8/8/8/8/1N2K3", false},
             Case{"4k3/8/8/8/8/8/4P3/4K3", false},
             Case{"4k3/4p3/8/8/8/8/8/4K3", false},
             Case{"4k3/8/8/8/8/8/8/R3K3", false},
             Case{"r3k3/8/8/8/8/8/8/4K3", false},
             Case{"4k3/8/8/8/8/8/8/3QK3", false},
             Case{"3qk3/8/8/8/8/8/8/4K3", false},
         }) {
        CAPTURE(board);
        CHECK(fromFen(std::string(board) + " w - - 0 1").insufficientMaterial() == draw);
        CHECK(fromFen(std::string(board) + " b - - 0 1").insufficientMaterial() == draw);
    }
}

TEST_CASE("one bishop each is a draw only on the same colour of square, for every pair of squares") {
    auto isDark = [](Square s) { return (fileOf(s) + rankOf(s)) % 2 == 0; };  // a1 is dark
    for (Square white = 0; white < 64; ++white)
        for (Square black = 0; black < 64; ++black) {
            if (white == black) continue;
            // Kings on ranks 1 and 8. White is to move, so its bishop must not attack the black king: that one stands
            // on the other colour of square.
            Square whiteKing = 0, blackKing = 56;
            while (whiteKing == white || whiteKing == black) ++whiteKing;
            while (blackKing == black || isDark(blackKing) == isDark(white)) ++blackKing;

            std::string board = "11111111/11111111/11111111/11111111/11111111/11111111/11111111/11111111";
            auto put = [&](char piece, Square s) { board[std::size_t((7 - rankOf(s)) * 9 + fileOf(s))] = piece; };
            put('B', white);
            put('b', black);
            put('K', whiteKing);
            put('k', blackKing);
            CAPTURE(board);
            CHECK(fromFen(board + " w - - 0 1").insufficientMaterial() == (isDark(white) == isDark(black)));
        }
}

TEST_CASE("en passant square in a FEN is kept only if a pawn can legally capture") {
    struct Case {
        std::string fen;
        const char* stored;
    };
    for (const auto& [fen, stored] : {
             // A pawn on either side can capture
             Case{"4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 2", "d6"},
             Case{"4k3/8/8/4Pp2/8/8/8/4K3 w - f6 0 2", "f6"},
             Case{"4k3/8/8/8/3Pp3/8/8/4K3 b - d3 0 1", "d3"},
             Case{"4k3/8/8/8/4pP2/8/8/4K3 b - f3 0 1", "f3"},
             Case{"4k3/8/8/pP6/8/8/8/4K3 w - a6 0 2", "a6"},
             Case{"4k3/8/8/8/6pP/8/8/4K3 b - h3 0 1", "h3"},
             // No pawn beside it
             Case{"4k3/8/8/3p4/8/8/4P3/4K3 w - d6 0 2", "-"},
             Case{"4k3/8/8/3p4/4P3/8/8/4K3 w - d6 0 2", "-"},
             Case{"4k3/8/8/p6P/7P/8/8/4K3 w - a6 0 2", "-"},
             Case{"4k3/8/8/3pN3/8/8/8/4K3 w - d6 0 2", "-"},
             // The capturer is pinned on its file
             Case{"4k3/4r3/8/3pP3/8/8/8/4K3 w - d6 0 2", "-"},
             Case{"4k3/8/8/8/3Pp3/8/4R3/4K3 b - d3 0 1", "-"},
             // Two capturers, one of them pinned
             Case{"4k3/4r3/8/2PpP3/8/8/8/4K3 w - d6 0 2", "d6"},
             Case{"4k3/2r5/8/2PpP3/8/8/8/2K5 w - d6 0 2", "d6"},
             // Pinned on the diagonal it captures along, so the capture is legal
             Case{"4k3/2b5/8/3pP3/8/6K1/8/8 w - d6 0 2", "d6"},
             // Both pawns leaving the rank exposes the king
             Case{"4k3/8/8/K2pP2r/8/8/8/8 w - d6 0 2", "-"},
             Case{"8/8/8/8/k2Pp2R/8/8/4K3 b - d3 0 1", "-"},
             // The captured pawn leaving a diagonal exposes the king
             Case{"4k2b/8/8/3Pp3/8/2K5/8/8 w - e6 0 2", "-"},
             // The pushed pawn gives check, and capturing it ends the check
             Case{"4k3/8/8/3pP3/2K5/8/8/8 w - d6 0 2", "d6"},
             Case{"8/8/8/2k5/3Pp3/8/8/4K3 b - d3 0 1", "d3"},
             // Another piece gives check, and capturing does not help
             Case{"4k3/8/8/3pP3/8/8/8/r3K3 w - d6 0 2", "-"},
         }) {
        CAPTURE(fen);
        const Position pos = fromFen(fen);
        const std::string text = pos.toFen();
        CHECK(text.substr(text.find(" - ") + 3, 2) == (stored == std::string("-") ? "- " : stored));
        CHECK(pos.epSquare() == (stored == std::string("-") ? NoSquare : at(stored)));
        // Dropping the square gives the same fingerprint as never having had one.
        std::string without = fen;
        without.replace(without.find(" - ") + 3, 2, "-");
        CHECK((fromFen(without).key() == pos.key()) == (pos.epSquare() == NoSquare));
    }
}

// Everything a position knows must agree with what a fresh one, read from its FEN, works out from scratch.
static void checkAgainstFen(const Position& pos) {
    const std::string fen = pos.toFen();
    CAPTURE(fen);
    const Position fresh = fromFen(fen);
    CHECK(pos.key() == fresh.key());
    CHECK(pos.epSquare() == fresh.epSquare());
    CHECK(pos.occupied() == fresh.occupied());
    for (Color c : {White, Black}) {
        CHECK(pos.pieces(c) == fresh.pieces(c));
        CHECK(pos.king(c) == fresh.king(c));
        for (PieceType t : {Pawn, Knight, Bishop, Rook, Queen, King}) CHECK(pos.pieces(c, t) == fresh.pieces(c, t));
    }
    for (Square s = 0; s < 64; ++s) CHECK(pos.pieceOn(s) == fresh.pieceOn(s));
    CHECK(pos.sideToMove() == fresh.sideToMove());
    CHECK(pos.castling() == fresh.castling());
    CHECK(pos.halfmove() == fresh.halfmove());
}

static Move move(std::string_view from, std::string_view to, MoveKind kind = Normal, PieceType promotion = Knight) {
    return makeMove(at(from), at(to), kind, promotion);
}

// The position after a legal move, as a FEN
static std::string afterMove(std::string_view fen, Move m) {
    CAPTURE(fen);
    CAPTURE(toText(m));
    Position pos = fromFen(fen);
    CHECK(pos.play(m));
    checkAgainstFen(pos);
    return pos.toFen();
}

TEST_CASE("play: quiet move") {
    CHECK(afterMove("4k3/8/8/8/8/8/8/R3K3 w - - 7 20", move("a1", "a6")) == "4k3/8/R7/8/8/8/8/4K3 b - - 8 20");
    CHECK(afterMove("4k2r/8/8/8/8/8/8/4K3 b - - 0 20", move("h8", "h3")) == "4k3/8/8/8/8/7r/8/4K3 w - - 1 21");
}

TEST_CASE("play: pawn moves and captures reset the halfmove counter") {
    CHECK(afterMove("4k3/8/8/8/8/4P3/8/4K3 w - - 7 20", move("e3", "e4")) == "4k3/8/8/8/4P3/8/8/4K3 b - - 0 20");
    CHECK(afterMove("4k3/4p3/8/8/8/8/8/4K3 b - - 7 20", move("e7", "e6")) == "4k3/8/4p3/8/8/8/8/4K3 w - - 0 21");
    CHECK(afterMove("4k3/8/8/8/8/8/4P3/4K3 w - - 7 20", move("e2", "e4")) == "4k3/8/8/8/4P3/8/8/4K3 b - - 0 20");
    CHECK(afterMove("4k3/4p3/8/8/8/8/8/4K3 b - - 7 20", move("e7", "e5")) == "4k3/8/8/4p3/8/8/8/4K3 w - - 0 21");

    CHECK(afterMove("4k3/8/r7/8/8/8/8/R3K3 w - - 7 20", move("a1", "a6")) == "4k3/8/R7/8/8/8/8/4K3 b - - 0 20");
    CHECK(afterMove("4k3/8/r7/8/8/8/8/N3K3 b - - 7 20", move("a6", "a1")) == "4k3/8/8/8/8/8/8/r3K3 w - - 0 21");
    CHECK(afterMove("4k3/8/8/3p4/4P3/8/8/4K3 w - - 7 20", move("e4", "d5")) == "4k3/8/8/3P4/8/8/8/4K3 b - - 0 20");
    CHECK(afterMove("4k3/8/8/3p4/4P3/8/8/4K3 b - - 7 20", move("d5", "e4")) == "4k3/8/8/8/4p3/8/8/4K3 w - - 0 21");
}

TEST_CASE("play: en passant takes the pawn beside the target square") {
    CHECK(afterMove("4k3/8/8/2pP4/8/8/8/4K3 w - c6 0 20", move("d5", "c6", EnPassant)) ==
          "4k3/8/2P5/8/8/8/8/4K3 b - - 0 20");
    CHECK(afterMove("4k3/8/8/3Pp3/8/8/8/4K3 w - e6 0 20", move("d5", "e6", EnPassant)) ==
          "4k3/8/4P3/8/8/8/8/4K3 b - - 0 20");
    CHECK(afterMove("4k3/8/8/8/2Pp4/8/8/4K3 b - c3 0 20", move("d4", "c3", EnPassant)) ==
          "4k3/8/8/8/8/2p5/8/4K3 w - - 0 21");
    CHECK(afterMove("4k3/8/8/8/3pP3/8/8/4K3 b - e3 0 20", move("d4", "e3", EnPassant)) ==
          "4k3/8/8/8/8/4p3/8/4K3 w - - 0 21");
}

TEST_CASE("play: any other move gives up en passant") {
    CHECK(afterMove("4k3/8/8/2pP4/8/8/8/4K3 w - c6 0 20", move("e1", "e2")) == "4k3/8/8/2pP4/8/8/4K3/8 b - - 1 20");
    CHECK(afterMove("4k3/8/8/8/2Pp4/8/8/4K3 b - c3 0 20", move("d4", "d3")) == "4k3/8/8/8/2P5/3p4/8/4K3 w - - 0 21");
}

TEST_CASE("play: castling moves the rook too") {
    CHECK(afterMove("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 7 20", move("e1", "g1", Castling)) ==
          "r3k2r/8/8/8/8/8/8/R4RK1 b kq - 8 20");
    CHECK(afterMove("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 7 20", move("e1", "c1", Castling)) ==
          "r3k2r/8/8/8/8/8/8/2KR3R b kq - 8 20");
    CHECK(afterMove("r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 7 20", move("e8", "g8", Castling)) ==
          "r4rk1/8/8/8/8/8/8/R3K2R w KQ - 8 21");
    CHECK(afterMove("r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 7 20", move("e8", "c8", Castling)) ==
          "2kr3r/8/8/8/8/8/8/R3K2R w KQ - 8 21");
}

TEST_CASE("play: promotion to each piece, with and without capture") {
    for (PieceType t : {Knight, Bishop, Rook, Queen}) {
        const std::string white(1, "PNBRQ"[t]), black(1, "pnbrq"[t]);
        CAPTURE(white);
        CHECK(afterMove("n7/1P6/8/8/8/k7/8/4K3 w - - 7 20", move("b7", "b8", Promotion, t)) ==
              "n" + white + "6/8/8/8/8/k7/8/4K3 b - - 0 20");
        CHECK(afterMove("n7/1P6/8/8/8/k7/8/4K3 w - - 7 20", move("b7", "a8", Promotion, t)) ==
              white + "7/8/8/8/8/k7/8/4K3 b - - 0 20");
        CHECK(afterMove("4k3/8/K7/8/8/8/1p6/N7 b - - 7 20", move("b2", "b1", Promotion, t)) ==
              "4k3/8/K7/8/8/8/8/N" + black + "6 w - - 0 21");
        CHECK(afterMove("4k3/8/K7/8/8/8/1p6/N7 b - - 7 20", move("b2", "a1", Promotion, t)) ==
              "4k3/8/K7/8/8/8/8/" + black + "7 w - - 0 21");
    }
}

TEST_CASE("castling rights lost by king moves, rook moves and rook captures, for each corner") {
    struct Case {
        std::string fen;
        Move move;
        std::string rights;  // afterwards
    };
    for (const auto& [fen, m, rights] : {
             Case{"r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", move("e1", "e2"), "kq"},
             Case{"r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1", move("e8", "e7"), "KQ"},
             Case{"r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", move("a1", "b1"), "Kkq"},
             Case{"r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", move("h1", "h2"), "Qkq"},
             Case{"r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1", move("a8", "b8"), "KQk"},
             Case{"r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1", move("h8", "h7"), "KQq"},
             // A rook taking a rook costs both sides one
             Case{"r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", move("a1", "a8"), "Kk"},
             Case{"r3k2r/8/8/8/8/8/8/R3K2R b KQkq - 0 1", move("h8", "h1"), "Qq"},
             // Another piece takes it
             Case{"r3k2r/8/5b2/8/8/8/8/R3K2R b KQkq - 0 1", move("f6", "a1"), "Kkq"},
             Case{"r3k2r/8/2b5/8/8/8/8/R3K2R b KQkq - 0 1", move("c6", "h1"), "Qkq"},
             Case{"r3k2r/8/8/8/8/5B2/8/R3K2R w KQkq - 0 1", move("f3", "a8"), "KQk"},
             Case{"r3k2r/8/8/8/8/2B5/8/R3K2R w KQkq - 0 1", move("c3", "h8"), "KQq"},
             // A promoting pawn takes it
             Case{"r3k2r/8/8/8/8/8/1p6/R3K2R b KQkq - 0 1", move("b2", "a1", Promotion, Queen), "Kkq"},
             Case{"r3k2r/8/8/8/8/8/6p1/R3K2R b KQkq - 0 1", move("g2", "h1", Promotion, Rook), "Qkq"},
             Case{"r3k2r/1P6/8/8/8/8/8/R3K2R w KQkq - 0 1", move("b7", "a8", Promotion, Knight), "KQk"},
             Case{"r3k2r/6P1/8/8/8/8/8/R3K2R w KQkq - 0 1", move("g7", "h8", Promotion, Bishop), "KQq"},
             // Rights already lost stay lost, and other moves cost nothing
             Case{"r3k2r/8/8/8/8/8/8/R3K2R w Q - 0 1", move("a1", "a2"), "-"},
             Case{"r3k2r/8/8/8/8/8/8/R3K2R w Kq - 0 1", move("a1", "a2"), "Kq"},
             Case{"rn2k2r/8/8/8/8/8/8/RN2K2R w KQkq - 0 1", move("b1", "c3"), "KQkq"},
             Case{"rn2k2r/8/8/8/8/8/8/RN2K2R b KQkq - 0 1", move("b8", "c6"), "KQkq"},
         }) {
        const std::string after = afterMove(fen, m);
        const std::size_t start = after.find(' ') + 3;
        CHECK(after.substr(start, after.find(' ', start) - start) == rights);
    }
}

TEST_CASE("play returns false if the mover's king is left attacked") {
    struct Case {
        std::string fen;
        Move move;
        bool legal;
    };
    for (const auto& [fen, m, legal] : {
             // A pinned piece leaves the line, or stays on it
             Case{"4r1k1/8/8/8/8/8/4R3/4K3 w - - 0 1", move("e2", "d2"), false},
             Case{"4r1k1/8/8/8/8/8/4R3/4K3 w - - 0 1", move("e2", "e5"), true},
             Case{"4r1k1/8/8/8/8/8/4R3/4K3 w - - 0 1", move("e2", "e8"), true},
             Case{"4k3/4n3/8/8/8/8/8/4R1K1 b - - 0 1", move("e7", "c6"), false},
             Case{"6k1/8/8/8/7b/8/5P2/4K3 w - - 0 1", move("f2", "f3"), false},
             Case{"6k1/8/8/8/7b/6P1/8/4K3 w - - 0 1", move("g3", "h4"), true},
             Case{"4k3/3p4/8/1B6/8/8/8/6K1 b - - 0 1", move("d7", "d5"), false},
             // The king steps into attack, or out of it
             Case{"3r2k1/8/8/8/8/8/8/4K3 w - - 0 1", move("e1", "d1"), false},
             Case{"3r2k1/8/8/8/8/8/8/4K3 w - - 0 1", move("e1", "f1"), true},
             Case{"4k3/8/8/8/8/8/8/3R2K1 b - - 0 1", move("e8", "d7"), false},
             Case{"4k3/8/8/8/8/8/8/3R2K1 b - - 0 1", move("e8", "e7"), true},
             // It backs away along the line of the piece giving check
             Case{"4r1k1/8/8/8/8/8/4K3/8 w - - 0 1", move("e2", "e1"), false},
             // It takes a piece that is guarded, or not
             Case{"3r2k1/8/8/8/8/8/3n4/4K3 w - - 0 1", move("e1", "d2"), false},
             Case{"6k1/8/8/8/8/8/3n4/4K3 w - - 0 1", move("e1", "d2"), true},
             // In check, and another piece moves: ignoring the check, blocking it, or taking the attacker
             Case{"4r1k1/8/8/8/8/8/3R4/4K3 w - - 0 1", move("d2", "d8"), false},
             Case{"4r1k1/8/8/8/8/8/3R4/4K3 w - - 0 1", move("d2", "e2"), true},
             Case{"4r1k1/8/2B5/8/8/8/8/4K3 w - - 0 1", move("c6", "e8"), true},
             // Castling onto an attacked square
             Case{"4k1r1/8/8/8/8/8/8/4K2R w K - 0 1", move("e1", "g1", Castling), false},
             Case{"r3k3/8/8/8/8/8/8/2R3K1 b q - 0 1", move("e8", "c8", Castling), false},
             // En passant opens the rank
             Case{"4k3/8/8/K2pP2r/8/8/8/8 w - - 0 1", move("e5", "d6", EnPassant), false},
             Case{"8/8/8/8/k2Pp2R/8/8/4K3 b - - 0 1", move("e4", "d3", EnPassant), false},
         }) {
        CAPTURE(fen);
        CAPTURE(toText(m));
        CHECK(fromFen(fen).play(m) == legal);
    }
}

TEST_CASE("play: a double push stores the en passant square only if a pawn can legally capture") {
    struct Case {
        std::string fen;
        Move move;
        std::string stored;
    };
    for (const auto& [fen, m, stored] : {
             // An enemy pawn on either side
             Case{"4k3/8/8/8/3p4/8/4P3/4K3 w - - 0 1", move("e2", "e4"), "e3"},
             Case{"4k3/8/8/8/5p2/8/4P3/4K3 w - - 0 1", move("e2", "e4"), "e3"},
             Case{"4k3/4p3/8/3P4/8/8/8/4K3 b - - 0 1", move("e7", "e5"), "e6"},
             Case{"4k3/4p3/8/5P2/8/8/8/4K3 b - - 0 1", move("e7", "e5"), "e6"},
             Case{"4k3/8/8/8/1p6/8/P7/4K3 w - - 0 1", move("a2", "a4"), "a3"},
             Case{"4k3/7p/8/6P1/8/8/8/4K3 b - - 0 1", move("h7", "h5"), "h6"},
             // No enemy pawn beside it: none, one's own, one round the board's edge, or another piece
             Case{"4k3/8/8/8/8/8/4P3/4K3 w - - 0 1", move("e2", "e4"), "-"},
             Case{"4k3/8/8/8/3P4/8/4P3/4K3 w - - 0 1", move("e2", "e4"), "-"},
             Case{"4k3/8/8/7p/7p/8/P7/4K3 w - - 0 1", move("a2", "a4"), "-"},
             Case{"4k3/8/8/8/3n4/8/4P3/4K3 w - - 0 1", move("e2", "e4"), "-"},
             Case{"4k3/4p3/8/8/8/8/8/4K3 b - - 0 1", move("e7", "e5"), "-"},
             // Not a double push of a pawn
             Case{"4k3/8/8/8/3p4/4P3/8/4K3 w - - 0 1", move("e3", "e4"), "-"},
             Case{"5k2/8/8/8/3p4/8/4R3/4K3 w - - 0 1", move("e2", "e4"), "-"},
             Case{"4k3/4r3/8/3P4/8/8/8/3K4 b - - 0 1", move("e7", "e5"), "-"},
             // The capturer is pinned
             Case{"3k4/8/8/8/3p4/8/4P3/3RK3 w - - 0 1", move("e2", "e4"), "-"},
             Case{"3rk3/4p3/8/3P4/8/8/8/3K4 b - - 0 1", move("e7", "e5"), "-"},
             // Both pawns leaving the rank exposes the king
             Case{"8/8/8/8/R2p3k/8/4P3/4K3 w - - 0 1", move("e2", "e4"), "-"},
             Case{"4k3/4p3/8/r2P3K/8/8/8/8 b - - 0 1", move("e7", "e5"), "-"},
             // The pushed pawn gives check, and may be captured
             Case{"8/8/8/3k4/3p4/8/4P3/4K3 w - - 0 1", move("e2", "e4"), "e3"},
             Case{"4k3/4p3/8/3P4/3K4/8/8/8 b - - 0 1", move("e7", "e5"), "e6"},
         }) {
        const std::string after = afterMove(fen, m);
        const std::size_t start = after.find(" - ") + 3;
        CHECK(after.substr(start, after.find(' ', start) - start) == stored);
    }
}

// Plays the moves from the start position, checking each one.
static Position line(std::initializer_list<Move> moves) {
    Position pos = Position::start();
    for (Move m : moves) {
        CAPTURE(toText(m));
        CHECK(pos.play(m));
        checkAgainstFen(pos);
    }
    return pos;
}

TEST_CASE("fingerprint: two move orders agree, and different positions differ") {
    const Move nf3 = move("g1", "f3"), nc3 = move("b1", "c3"), nf6 = move("g8", "f6"), nc6 = move("b8", "c6");
    const Position pos = line({nf3, nf6, nc3, nc6});
    CHECK(pos.key() == line({nc3, nc6, nf3, nf6}).key());
    CHECK(pos.key() == line({nc3, nf6, nf3, nc6}).key());

    // Out and back again: the start position, with other counters
    const Position back = line({nf3, nf6, move("f3", "g1"), move("f6", "g8")});
    CHECK(back.key() == Position::start().key());
    CHECK(back.halfmove() == 4);

    // Double pushes leave no trace when nothing can capture en passant.
    const Move e4 = move("e2", "e4"), e5 = move("e7", "e5"), d4 = move("d2", "d4"), d5 = move("d7", "d5");
    CHECK(line({e4, e5, d4, d5}).key() == line({d4, d5, e4, e5}).key());

    // The same board with a different side to move, rights or en passant square
    const std::uint64_t key = fromFen("r3k2r/8/8/3pP3/8/8/8/R3K2R w KQkq - 0 1").key();
    CHECK(key != fromFen("r3k2r/8/8/3pP3/8/8/8/R3K2R b KQkq - 0 1").key());
    for (const char* rights : {"-", "K", "Q", "k", "q", "Qkq", "Kkq", "KQq", "KQk"})
        CHECK(key != fromFen(std::string("r3k2r/8/8/3pP3/8/8/8/R3K2R w ") + rights + " - 0 1").key());
    CHECK(key != fromFen("r3k2r/8/8/3pP3/8/8/8/R3K2R w KQkq d6 0 1").key());
}

TEST_CASE("counters go on past the largest values a FEN may contain") {
    Position pos = fromFen("4k3/8/8/8/8/8/8/4K3 b - - 1000 10000");
    CHECK(pos.play(move("e8", "e7")));
    CHECK(pos.toFen() == "8/4k3/8/8/8/8/8/4K3 w - - 1001 10001");
}

TEST_CASE("playNull passes the turn") {
    Position pos = fromFen("4k3/8/8/3pP3/8/8/8/4K3 w - d6 12 34");
    pos.playNull();
    CHECK(pos.toFen() == "4k3/8/8/3pP3/8/8/8/4K3 b - - 0 34");
    checkAgainstFen(pos);
    pos.playNull();
    CHECK(pos.toFen() == "4k3/8/8/3pP3/8/8/8/4K3 w - - 0 34");
    checkAgainstFen(pos);

    Position black = fromFen("4k3/8/8/8/3pP3/8/8/4K3 b - e3 12 34");
    black.playNull();
    CHECK(black.toFen() == "4k3/8/8/8/3pP3/8/8/4K3 w - - 0 34");
    checkAgainstFen(black);

    // Twice restores the fingerprint if there was no en passant square.
    for (const char* fen : {"r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 5 9", "r3k2r/8/8/8/8/8/8/R3K2R b Kq - 5 9"}) {
        const Position before = fromFen(fen);
        Position twice = before;
        twice.playNull();
        CHECK(twice.key() != before.key());
        CHECK(twice.halfmove() == 0);
        checkAgainstFen(twice);
        twice.playNull();
        CHECK(twice.key() == before.key());
    }
}

// What `after` must be, worked out from `before` and the move alone. checkAgainstFen() cannot see a mistake that
// play() also writes into the FEN, such as a counter that was not reset.
static void checkAgainstMove(const Position& before, Move m, const Position& after) {
    const Color us = before.sideToMove(), them = opposite(us);
    const Piece moved = before.pieceOn(m.from());
    const bool pawn = moved == makePiece(us, Pawn), capture = before.pieceOn(m.to()) != NoPiece;

    Piece board[64];
    for (Square s = 0; s < 64; ++s) board[s] = before.pieceOn(s);
    board[m.from()] = NoPiece;
    board[m.to()] = m.kind() == Promotion ? makePiece(us, m.promotion()) : moved;
    // En passant: the captured pawn is on the rank the capturer left and the file it went to.
    if (m.kind() == EnPassant) board[m.from() / 8 * 8 + m.to() % 8] = NoPiece;
    if (m.kind() == Castling) {
        const Square a = m.from() / 8 * 8;
        const bool kingSide = m.to() == a + 6;
        board[kingSide ? a + 7 : a] = NoPiece;
        board[kingSide ? a + 5 : a + 3] = makePiece(us, Rook);
    }
    for (Square s = 0; s < 64; ++s) CHECK(after.pieceOn(s) == board[s]);

    CHECK(after.sideToMove() == them);
    CHECK(after.halfmove() == (pawn || capture ? 0 : before.halfmove() + 1));
    auto moveNumber = [](const Position& pos) {
        const std::string fen = pos.toFen();
        return std::stoi(fen.substr(fen.rfind(' ')));
    };
    CHECK(moveNumber(after) == moveNumber(before) + (us == Black ? 1 : 0));

    // A right is lost when a move starts or ends on the home square of its king or rook, and only then.
    int rights = before.castling();
    for (const auto& [right, king, rook] : {std::array{1, 4, 7}, {2, 4, 0}, {4, 60, 63}, {8, 60, 56}})
        for (Square s : {m.from(), m.to()})
            if (s == king || s == rook) rights &= ~right;
    CHECK(after.castling() == rights);

    // After a double push, try the captures themselves.
    Square ep = NoSquare;
    if (pawn && std::abs(m.to() - m.from()) == 16)
        for (Square from : {m.to() - 1, m.to() + 1}) {
            const Square target = (m.from() + m.to()) / 2;
            Position next = after;
            if (from / 8 == m.to() / 8 && after.pieceOn(from) == makePiece(them, Pawn) &&
                next.play(makeMove(from, target, EnPassant)))
                ep = target;
        }
    CHECK(after.epSquare() == ep);
}

TEST_CASE("random games: the fingerprint and everything else equal a fresh position after every move") {
    int castles[2][2] = {}, enPassant[2] = {}, promotions[2][2][Queen + 1] = {}, rooksTakenAtHome[2] = {};
    const Keys keys;
    playRandomGames([&](const Position& before, Move m, const Position& after) {
        CAPTURE(before.toFen());
        CAPTURE(toText(m));
        checkAgainstMove(before, m, after);
        checkAgainstFen(after);
        CHECK(after.key() == keys.of(after));

        const Color us = before.sideToMove();
        const bool capture = before.pieceOn(m.to()) != NoPiece;
        if (m.kind() == Castling) ++castles[us][m.to() > m.from()];
        if (m.kind() == EnPassant) ++enPassant[us];
        if (m.kind() == Promotion) ++promotions[us][capture][m.promotion()];
        // The mover's own rights cannot change because of a capture on the far side.
        const int theirs = us == White ? 12 : 3;
        if (capture && (before.castling() & theirs) != (after.castling() & theirs)) ++rooksTakenAtHome[us];
    });

    // Every special kind of move has been played, by both sides.
    for (Color us : {White, Black}) {
        CAPTURE(int(us));
        CHECK(castles[us][0] > 0);
        CHECK(castles[us][1] > 0);
        CHECK(enPassant[us] > 0);
        CHECK(rooksTakenAtHome[us] > 0);
        for (PieceType t : {Knight, Bishop, Rook, Queen}) {
            CAPTURE(int(t));
            CHECK(promotions[us][0][t] > 0);
            CHECK(promotions[us][1][t] > 0);
        }
    }
}

TEST_SUITE_END();
