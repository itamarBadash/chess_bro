#pragma once

#include "types.h"

#include <immintrin.h>

namespace cb::attacks {

struct Slider {
    Bitboard mask;  // squares that can block the piece, without the board edges
    std::uint32_t offset;
};
struct Tables {
    Bitboard pawn[2][64], knight[64], king[64];
    Slider bishop[64], rook[64];
    Bitboard sliderAttacks[107648];  // 5,248 bishop + 102,400 rook
};
// Built as the program starts, before main. No other static object may use it while it is being built.
extern const Tables tables;

inline Bitboard pawn(Color c, Square s) { return tables.pawn[c][s]; }
inline Bitboard knight(Square s) { return tables.knight[s]; }
inline Bitboard king(Square s) { return tables.king[s]; }

inline Bitboard bishop(Square s, Bitboard occupied) {
    const Slider& slider = tables.bishop[s];
    return tables.sliderAttacks[slider.offset + _pext_u64(occupied, slider.mask)];
}
inline Bitboard rook(Square s, Bitboard occupied) {
    const Slider& slider = tables.rook[s];
    return tables.sliderAttacks[slider.offset + _pext_u64(occupied, slider.mask)];
}
inline Bitboard queen(Square s, Bitboard occupied) { return bishop(s, occupied) | rook(s, occupied); }

}  // namespace cb::attacks
