#include "movegen.h"

#include "attacks.h"

#include <initializer_list>

namespace cb {
namespace {

template <typename Attacks>
void addPieceMoves(Bitboard pieces, Bitboard targets, Attacks attacks, MoveList& out) {
    while (pieces) {
        const Square from = popLowestSquare(pieces);
        Bitboard squares = attacks(from) & targets;
        while (squares) out.add(makeMove(from, popLowestSquare(squares)));
    }
}

void addPawnMoves(const Position& pos, bool noisy, MoveList& out) {
    const Color us = pos.sideToMove();
    const Bitboard empty = ~pos.occupied(), lastRank = us == White ? 0xFFULL << 56 : 0xFF;
    const Square ep = pos.epSquare();
    const Bitboard capturable = pos.pieces(opposite(us)) | (ep == NoSquare ? 0 : bit(ep));
    const int forward = us == White ? 8 : -8, startRank = us == White ? 1 : 6;

    Bitboard pawns = pos.pieces(us, Pawn);
    while (pawns) {
        const Square from = popLowestSquare(pawns);
        const Bitboard push = bit(from + forward) & empty;
        Bitboard targets;
        if (noisy) {
            targets = (attacks::pawn(us, from) & capturable) | (push & lastRank);
        } else {
            targets = push;
            if (targets && rankOf(from) == startRank) targets |= bit(from + 2 * forward) & empty;
        }
        while (targets) {
            const Square to = popLowestSquare(targets);
            if (bit(to) & lastRank) {
                // Without a capture, only the queen is noisy.
                const bool capture = to != from + forward;
                if (noisy) out.add(makeMove(from, to, Promotion, Queen));
                if (noisy == capture)
                    for (PieceType t : {Rook, Bishop, Knight}) out.add(makeMove(from, to, Promotion, t));
            } else {
                out.add(makeMove(from, to, to == ep ? EnPassant : Normal));
            }
        }
    }
}

// Whether the king may land on its target square is left to play().
void addCastling(const Position& pos, MoveList& out) {
    const Color us = pos.sideToMove(), them = opposite(us);
    const int rights = pos.castling() >> (us == White ? 0 : 2);  // 1 king side, 2 queen side
    // This early return only saves the check test when there are no rights. The lines below test each right again,
    // so no test can tell "&" from "|" here.
    if (!(rights & 3) || pos.inCheck()) return;

    const Square a1 = us == White ? 0 : 56, king = a1 + 4;
    const Bitboard occupied = pos.occupied() >> a1;
    if ((rights & 2) && !(occupied & 0x0E) && !pos.isAttacked(a1 + 3, them)) out.add(makeMove(king, a1 + 2, Castling));
    if ((rights & 1) && !(occupied & 0x60) && !pos.isAttacked(a1 + 5, them)) out.add(makeMove(king, a1 + 6, Castling));
}

void addGroup(const Position& pos, bool noisy, MoveList& out) {
    const Color us = pos.sideToMove();
    const Bitboard occupied = pos.occupied();
    const Bitboard targets = noisy ? pos.pieces(opposite(us)) : ~occupied;

    addPawnMoves(pos, noisy, out);
    addPieceMoves(pos.pieces(us, Knight), targets, attacks::knight, out);
    addPieceMoves(pos.pieces(us, Bishop), targets, [&](Square s) { return attacks::bishop(s, occupied); }, out);
    addPieceMoves(pos.pieces(us, Rook), targets, [&](Square s) { return attacks::rook(s, occupied); }, out);
    addPieceMoves(pos.pieces(us, Queen), targets, [&](Square s) { return attacks::queen(s, occupied); }, out);
    addPieceMoves(pos.pieces(us, King), targets, attacks::king, out);
    if (!noisy) addCastling(pos, out);
}

}  // namespace

void generate(const Position& pos, Gen kind, MoveList& out) {
    if (kind != Gen::Quiet) addGroup(pos, true, out);
    if (kind != Gen::Noisy) addGroup(pos, false, out);
}

void generateLegal(const Position& pos, MoveList& out) {
    MoveList all;
    generate(pos, Gen::All, all);
    for (int i = 0; i < all.size; ++i) {
        Position next = pos;
        if (next.play(all.moves[i])) out.add(all.moves[i]);
    }
}

bool isNoisy(const Position& pos, Move m) {
    return pos.pieceOn(m.to()) != NoPiece || m.kind() == EnPassant || (m.kind() == Promotion && m.promotion() == Queen);
}

std::uint64_t perft(const Position& pos, int depth) {
    if (depth == 0) return 1;
    MoveList moves;
    generate(pos, Gen::All, moves);
    std::uint64_t total = 0;
    for (int i = 0; i < moves.size; ++i) {
        Position next = pos;
        if (next.play(moves.moves[i])) total += perft(next, depth - 1);
    }
    return total;
}

}  // namespace cb
