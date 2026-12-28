#include "position.h"

#include "attacks.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <charconv>
#include <cstdlib>

namespace cb {
namespace {

struct Keys {
    std::uint64_t piece[12][64], castling[16], epFile[8], blackToMove;
};

constexpr Keys makeKeys() {
    Keys k{};
    SplitMix64 random{0x63686573735F6272};
    for (auto& squares : k.piece)
        for (auto& key : squares) key = random.next();
    for (auto& key : k.castling) key = random.next();
    for (auto& key : k.epFile) key = random.next();
    k.blackToMove = random.next();
    return k;
}
constexpr Keys keys = makeKeys();

// The castling rights that survive a move from or to each square.
constexpr std::array<std::uint8_t, 64> makeKeep() {
    std::array<std::uint8_t, 64> keep;
    keep.fill(15);
    keep[0] = 15 - 2;       // a1
    keep[4] = 15 - 1 - 2;   // e1
    keep[7] = 15 - 1;       // h1
    keep[56] = 15 - 8;      // a8
    keep[60] = 15 - 4 - 8;  // e8
    keep[63] = 15 - 4;      // h8
    return keep;
}
constexpr auto keep = makeKeep();

constexpr std::string_view PieceLetters = "PNBRQKpnbrqk";
constexpr std::string_view CastlingLetters = "KQkq";

// The whole text must be a number from `low` to `high`.
bool parseNumber(std::string_view text, unsigned low, unsigned high, std::uint16_t& out) {
    unsigned value = 0;
    const char* end = text.data() + text.size();
    const auto [stop, problem] = std::from_chars(text.data(), end, value);
    if (problem != std::errc{} || stop != end || value < low || value > high) return false;
    out = std::uint16_t(value);
    return true;
}

// Pawns, plus the pieces that can only have come from promotion.
int pawnsAndPromoted(const Position& pos, Color c) {
    auto beyond = [&](PieceType t, int atStart) { return std::max(0, std::popcount(pos.pieces(c, t)) - atStart); };
    return beyond(Pawn, 0) + beyond(Knight, 2) + beyond(Bishop, 2) + beyond(Rook, 2) + beyond(Queen, 1);
}

}  // namespace

std::optional<Position> Position::fromFen(std::string_view fen, std::string& error) {
    auto fail = [&](const char* rule) {
        error = rule;
        return std::nullopt;
    };

    // 1. Fields, separated by one or more spaces
    std::string_view fields[6] = {"", "", "", "", "0", "1"};
    int count = 0;
    for (std::size_t i = fen.find_first_not_of(' '); i != fen.npos; i = fen.find_first_not_of(' ', i)) {
        if (count == 6) return fail("FEN must have 4 to 6 fields");
        const std::size_t end = std::min(fen.find(' ', i), fen.size());
        fields[count++] = fen.substr(i, end - i);
        i = end;
    }
    if (count < 4) return fail("FEN must have 4 to 6 fields");
    const auto [board, side, castling, enPassant, halfmove, moveNumber] = fields;

    Position pos{};
    std::fill_n(pos.board, 64, NoPiece);

    // 2. Board, from a8 to h1
    constexpr const char* BadBoard = "board must have 8 ranks of exactly 8 squares, using only PNBRQKpnbrqk1-8";
    int file = 0, rank = 7;
    for (char c : board) {
        if (c == '/') {
            if (file != 8 || rank == 0) return fail(BadBoard);
            file = 0;
            --rank;
        } else if (c >= '1' && c <= '8') {
            file += c - '0';
            if (file > 8) return fail(BadBoard);
        } else {
            const std::size_t piece = PieceLetters.find(c);
            if (piece == PieceLetters.npos || file == 8) return fail(BadBoard);
            pos.put(Piece(piece), rank * 8 + file++);
        }
    }
    if (file != 8 || rank != 0) return fail(BadBoard);

    // 3 and 4. Which pieces are on the board
    for (Color c : {White, Black})
        if (std::popcount(pos.pieces(c, King)) != 1) return fail("each side must have exactly one king");
    if (pos.byType[Pawn] & 0xFF000000000000FF) return fail("no pawn may be on rank 1 or 8");
    for (Color c : {White, Black})
        if (pawnsAndPromoted(pos, c) > 8)
            return fail("a side may have at most 8 pawns and promoted pieces together");

    // 5. Side to move
    if (side != "w" && side != "b") return fail("side to move must be w or b");
    pos.stm = side == "w" ? White : Black;
    const Color us = pos.stm, them = opposite(us);
    if (pos.isAttacked(pos.king(them), us)) return fail("the side that is not to move must not be in check");

    // 6. Castling
    if (castling != "-")
        for (char c : castling) {
            const std::size_t i = CastlingLetters.find(c);
            constexpr const char* BadCastling =
                "castling must be - or distinct letters from KQkq, each with its king and rook at home";
            if (i == CastlingLetters.npos || (pos.castlingRights >> i & 1)) return fail(BadCastling);
            const Color owner = i < 2 ? White : Black;
            const Square a1 = owner == White ? 0 : 56, king = a1 + 4, rook = i % 2 == 0 ? a1 + 7 : a1;
            if (pos.board[king] != makePiece(owner, King) || pos.board[rook] != makePiece(owner, Rook))
                return fail(BadCastling);
            pos.castlingRights |= std::uint8_t(1 << i);
        }

    // 7. En passant
    pos.ep = NoSquare;
    if (enPassant != "-") {
        constexpr const char* BadEnPassant =
            "en passant must be - or the empty square behind an enemy pawn that has just moved two squares";
        const char epRank = us == White ? '6' : '3';
        if (enPassant.size() != 2 || enPassant[0] < 'a' || enPassant[0] > 'h' || enPassant[1] != epRank)
            return fail(BadEnPassant);
        const Square target = (enPassant[1] - '1') * 8 + (enPassant[0] - 'a');
        const int forward = us == White ? 8 : -8;
        if (pos.board[target] != NoPiece || pos.board[target - forward] != makePiece(them, Pawn) ||
            pos.board[target + forward] != NoPiece)
            return fail(BadEnPassant);
        if (pos.canCaptureEnPassant(target)) pos.ep = std::uint8_t(target);
    }

    // 8. Counters
    if (!parseNumber(halfmove, 0, 1000, pos.halfmoves))
        return fail("halfmove clock must be a whole number from 0 to 1000");
    if (!parseNumber(moveNumber, 1, 10000, pos.fullmoves))
        return fail("move number must be a whole number from 1 to 10000");

    pos.fingerprint = pos.computeKey();
    return pos;
}

Position Position::start() {
    std::string error;
    return *fromFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", error);
}

std::string Position::toFen() const {
    std::string fen;
    for (int rank = 7; rank >= 0; --rank) {
        int empty = 0;
        for (int file = 0; file < 8; ++file) {
            const Piece p = board[rank * 8 + file];
            if (p == NoPiece) {
                ++empty;
                continue;
            }
            if (empty) fen += char('0' + empty);
            empty = 0;
            fen += PieceLetters[p];
        }
        if (empty) fen += char('0' + empty);
        if (rank) fen += '/';
    }

    fen += stm == White ? " w " : " b ";
    if (!castlingRights) fen += '-';
    for (int i = 0; i < 4; ++i)  // "<=" would change nothing, as no fifth right exists
        if (castlingRights >> i & 1) fen += CastlingLetters[i];

    fen += ' ';
    if (ep == NoSquare) {
        fen += '-';
    } else {
        fen += char('a' + fileOf(ep));
        fen += char('1' + rankOf(ep));
    }
    return fen + ' ' + std::to_string(halfmoves) + ' ' + std::to_string(fullmoves);
}

bool Position::play(Move m) {
    const Square from = m.from(), to = m.to();
    const Piece moved = board[from];
    assert(colorOf(moved) == stm);
    const Square captured = m.kind() == EnPassant ? to ^ 8 : to;  // the pawn beside the target square
    const bool capture = board[captured] != NoPiece;

    remove(from);
    if (capture) remove(captured);
    put(m.kind() == Promotion ? makePiece(stm, m.promotion()) : moved, to);
    if (m.kind() == Castling) {
        const bool kingSide = to > from;  // ">=" is the same: a move never stays put
        remove(kingSide ? to + 1 : to - 2);
        put(makePiece(stm, Rook), kingSide ? to - 1 : to + 1);
    }

    fingerprint ^= keys.castling[castlingRights];
    castlingRights &= keep[from] & keep[to];
    fingerprint ^= keys.castling[castlingRights];

    if (ep != NoSquare) fingerprint ^= keys.epFile[fileOf(ep)];
    ep = NoSquare;
    halfmoves = typeOf(moved) == Pawn || capture ? 0 : halfmoves + 1;
    fullmoves += stm == Black;
    stm = opposite(stm);
    fingerprint ^= keys.blackToMove;

    if (typeOf(moved) == Pawn && std::abs(to - from) == 16) {
        const Square target = (from + to) / 2;
        if (canCaptureEnPassant(target)) {
            ep = std::uint8_t(target);
            fingerprint ^= keys.epFile[fileOf(target)];
        }
    }
    return !isAttacked(king(opposite(stm)), stm);
}

void Position::playNull() {
    if (ep != NoSquare) fingerprint ^= keys.epFile[fileOf(ep)];
    ep = NoSquare;
    halfmoves = 0;
    stm = opposite(stm);
    fingerprint ^= keys.blackToMove;
}

Bitboard Position::attackersTo(Square s, Bitboard occupied) const {
    // A white pawn attacks s from the squares a black pawn on s would attack, and the other way round.
    return (attacks::pawn(Black, s) & pieces(White, Pawn)) | (attacks::pawn(White, s) & pieces(Black, Pawn)) |
           (attacks::knight(s) & byType[Knight]) | (attacks::king(s) & byType[King]) |
           (attacks::bishop(s, occupied) & (byType[Bishop] | byType[Queen])) |
           (attacks::rook(s, occupied) & (byType[Rook] | byType[Queen]));
}

bool Position::isAttacked(Square s, Color by) const { return attackersTo(s, occupied()) & byColor[by]; }

bool Position::inCheck() const { return isAttacked(king(stm), opposite(stm)); }

bool Position::insufficientMaterial() const {
    if (byType[Pawn] | byType[Rook] | byType[Queen]) return false;
    if (std::popcount(byType[Knight] | byType[Bishop]) <= 1) return true;

    constexpr Bitboard DarkSquares = 0xAA55AA55AA55AA55;
    return !byType[Knight] && std::popcount(pieces(White, Bishop)) == 1 && std::popcount(pieces(Black, Bishop)) == 1 &&
           std::popcount(byType[Bishop] & DarkSquares) != 1;
}

void Position::put(Piece p, Square s) {
    byType[typeOf(p)] |= bit(s);
    byColor[colorOf(p)] |= bit(s);
    board[s] = p;
    fingerprint ^= keys.piece[p][s];
}

void Position::remove(Square s) {
    const Piece p = board[s];
    assert(p != NoPiece);
    byType[typeOf(p)] ^= bit(s);
    byColor[colorOf(p)] ^= bit(s);
    board[s] = NoPiece;
    fingerprint ^= keys.piece[p][s];
}

std::uint64_t Position::computeKey() const {
    std::uint64_t key = keys.castling[castlingRights];
    for (Square s = 0; s < 64; ++s)
        if (board[s] != NoPiece) key ^= keys.piece[board[s]][s];
    if (ep != NoSquare) key ^= keys.epFile[fileOf(ep)];
    if (stm == Black) key ^= keys.blackToMove;
    return key;
}

bool Position::canCaptureEnPassant(Square target) const {
    const Color us = stm, them = opposite(us);
    const Bitboard pushed = bit(us == White ? target - 8 : target + 8);
    Bitboard capturers = attacks::pawn(them, target) & pieces(us, Pawn);
    while (capturers) {
        const Bitboard after = (occupied() ^ pushed ^ bit(popLowestSquare(capturers))) | bit(target);
        if (!(attackersTo(king(us), after) & byColor[them] & ~pushed)) return true;
    }
    return false;
}

}  // namespace cb
