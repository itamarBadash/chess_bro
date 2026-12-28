#include "attacks.h"

#include <bit>
#include <cassert>
#include <initializer_list>
#include <iterator>

namespace cb::attacks {
namespace {

struct Step {
    int file, rank;
};

// Walks each direction one square at a time, up to and including the first occupied square.
Bitboard walk(Square from, std::initializer_list<Step> steps, Bitboard occupied) {
    Bitboard attacked = 0;
    for (Step step : steps) {
        int file = fileOf(from) + step.file, rank = rankOf(from) + step.rank;
        while (file >= 0 && file < 8 && rank >= 0 && rank < 8) {
            const Bitboard square = bit(rank * 8 + file);
            attacked |= square;
            if (occupied & square) break;
            file += step.file;
            rank += step.rank;
        }
    }
    return attacked;
}

// Fills in one piece's 64 sliders, starting at `offset` in the shared table. Returns the next free offset.
std::uint32_t buildSliders(Tables& t, Slider (&sliders)[64], std::initializer_list<Step> steps, std::uint32_t offset) {
    constexpr Bitboard EdgeFiles = 0x8181818181818181, EdgeRanks = 0xFF000000000000FF;
    for (Square s = 0; s < 64; ++s) {
        // A piece standing on an edge can still be blocked along that edge.
        const Bitboard ownFile = 0x0101010101010101ULL << fileOf(s), ownRank = 0xFFULL << rankOf(s) * 8;
        const Bitboard edges = (EdgeFiles & ~ownFile) | (EdgeRanks & ~ownRank);
        const Bitboard mask = walk(s, steps, 0) & ~edges;
        sliders[s] = {mask, offset};
        const std::uint32_t arrangements = 1u << std::popcount(mask);
        for (std::uint32_t i = 0; i < arrangements; ++i) t.sliderAttacks[offset++] = walk(s, steps, _pdep_u64(i, mask));
    }
    return offset;
}

Tables build() {
    Tables t{};
    constexpr Bitboard Full = ~Bitboard{0};  // on a full board every walk is one step long
    for (Square s = 0; s < 64; ++s) {
        t.pawn[White][s] = walk(s, {{-1, 1}, {1, 1}}, Full);
        t.pawn[Black][s] = walk(s, {{-1, -1}, {1, -1}}, Full);
        t.knight[s] = walk(s, {{1, 2}, {2, 1}, {2, -1}, {1, -2}, {-1, -2}, {-2, -1}, {-2, 1}, {-1, 2}}, Full);
        t.king[s] = walk(s, {{0, 1}, {1, 1}, {1, 0}, {1, -1}, {0, -1}, {-1, -1}, {-1, 0}, {-1, 1}}, Full);
    }
    std::uint32_t offset = buildSliders(t, t.bishop, {{1, 1}, {1, -1}, {-1, -1}, {-1, 1}}, 0);
    offset = buildSliders(t, t.rook, {{0, 1}, {1, 0}, {0, -1}, {-1, 0}}, offset);
    assert(offset == std::size(t.sliderAttacks));
    return t;
}

}  // namespace

const Tables tables = build();

}  // namespace cb::attacks
