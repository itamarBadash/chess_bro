#pragma once

#include "types.h"

#include <optional>
#include <string>
#include <string_view>

namespace cb {

class Position {
public:
    // Checks every rule in the low-level design. On failure, `error` says which one was broken.
    static std::optional<Position> fromFen(std::string_view fen, std::string& error);
    static Position start();
    std::string toFen() const;

    // `m` must be roughly legal. Returns false if it leaves the mover's king attacked: then throw *this away.
    bool play(Move m);
    void playNull();  // passes the turn

    Bitboard pieces(Color c, PieceType t) const { return byColor[c] & byType[t]; }
    Bitboard pieces(Color c) const { return byColor[c]; }
    Bitboard occupied() const { return byColor[White] | byColor[Black]; }
    Piece pieceOn(Square s) const { return board[s]; }
    Color sideToMove() const { return stm; }
    int castling() const { return castlingRights; }
    Square epSquare() const { return ep; }
    int halfmove() const { return halfmoves; }
    std::uint64_t key() const { return fingerprint; }
    Square king(Color c) const { return lowestSquare(pieces(c, King)); }

    Bitboard attackersTo(Square s, Bitboard occupied) const;  // both colours
    bool isAttacked(Square s, Color by) const;
    bool inCheck() const;
    bool insufficientMaterial() const;

private:
    Bitboard byType[6], byColor[2];
    Piece board[64];
    std::uint64_t fingerprint;
    std::uint16_t halfmoves, fullmoves;
    std::uint8_t castlingRights, ep;  // rights: 1 K, 2 Q, 4 k, 8 q
    Color stm;

    // Both keep the fingerprint up to date.
    void put(Piece p, Square s);
    void remove(Square s);
    std::uint64_t computeKey() const;
    // Can the side to move legally capture en passant on `target`? The pushed pawn must be in place.
    bool canCaptureEnPassant(Square target) const;
};

}  // namespace cb
