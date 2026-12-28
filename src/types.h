#pragma once

#include <bit>
#include <cstdint>
#include <string>

namespace cb {

using Bitboard = std::uint64_t;
using Square = int;  // a1=0, b1=1 ... h1=7, a2=8 ... h8=63
constexpr Square NoSquare = 64;

constexpr int fileOf(Square s) { return s & 7; }
constexpr int rankOf(Square s) { return s >> 3; }
constexpr Bitboard bit(Square s) { return Bitboard{1} << s; }
constexpr Square lowestSquare(Bitboard b) { return std::countr_zero(b); }  // NoSquare if empty
constexpr Square popLowestSquare(Bitboard& b) {
    const Square s = lowestSquare(b);
    b &= b - 1;
    return s;
}

enum Color : std::uint8_t { White, Black };
enum PieceType : std::uint8_t { Pawn, Knight, Bishop, Rook, Queen, King, NoPieceType };
enum Piece : std::uint8_t { /* color * 6 + type, so 0..11 */ NoPiece = 12 };

constexpr Color opposite(Color c) { return Color(c ^ 1); }
constexpr Piece makePiece(Color c, PieceType t) { return Piece(c * 6 + t); }
constexpr Color colorOf(Piece p) { return Color(p / 6); }  // not for NoPiece
constexpr PieceType typeOf(Piece p) { return PieceType(p % 6); }

enum MoveKind : std::uint8_t { Normal, Promotion, EnPassant, Castling };

// Bits 0-5 from, 6-11 to, 12-13 promotion piece (0 = knight), 14-15 kind.
// Castling is the king's move. raw 0 means "no move".
struct Move {
    std::uint16_t raw;

    constexpr Square from() const { return raw & 63; }
    constexpr Square to() const { return raw >> 6 & 63; }
    constexpr PieceType promotion() const { return PieceType(Knight + (raw >> 12 & 3)); }
    constexpr MoveKind kind() const { return MoveKind(raw >> 14); }

    bool operator==(const Move&) const = default;
};

constexpr Move makeMove(Square from, Square to, MoveKind kind = Normal, PieceType promotion = Knight) {
    return {std::uint16_t(from | to << 6 | (promotion - Knight) << 12 | kind << 14)};
}

// Scores are plain int, always from the side to move's point of view.
constexpr int Infinite = 32000;            // outside every real score
constexpr int Mate = 31000;                // mate in n half-moves is Mate - n
constexpr int MaxPly = 128;                // longest line, in half-moves
constexpr int MateBound = Mate - MaxPly;   // at or beyond this, a score is a mate
constexpr int NoScore = 32001;             // "not computed"

inline std::string toText(Move m) {
    if (m.raw == 0) return "0000";
    auto square = [](Square s) { return std::string{char('a' + (s & 7)), char('1' + (s >> 3))}; };
    std::string text = square(m.from()) + square(m.to());
    if (m.kind() == Promotion) text += "nbrq"[m.promotion() - Knight];
    return text;
}

// Small random number generator. The same seed always gives the same numbers.
struct SplitMix64 {
    std::uint64_t state;

    constexpr std::uint64_t next() {
        std::uint64_t z = state += 0x9E3779B97F4A7C15;
        z = (z ^ z >> 30) * 0xBF58476D1CE4E5B9;
        z = (z ^ z >> 27) * 0x94D049BB133111EB;
        return z ^ z >> 31;
    }
};

}  // namespace cb
