#include "nnue.h"

#include <algorithm>
#include <immintrin.h>

namespace cb {
namespace {

// Adds the piece's weights to both views, or takes them away if `sign` is -1.
void change(const Network& net, Accumulator& acc, Piece p, Square s, int sign) {
    for (const Color view : {White, Black}) {
        const int input = (colorOf(p) == view ? 0 : 384) + 64 * typeOf(p) + (view == White ? s : s ^ 56);
        for (int i = 0; i < 128; ++i) acc.side[view][i] += std::int16_t(sign * net.inputWeights[input][i]);
    }
}

}  // namespace

void refresh(const Network& net, const Position& pos, Accumulator& out) {
    for (auto& totals : out.side) std::ranges::copy(net.inputBias, totals);
    for (Bitboard left = pos.occupied(); left;) {
        const Square s = popLowestSquare(left);
        change(net, out, pos.pieceOn(s), s, 1);
    }
}

void update(const Network& net, const Position& before, const Position& after, const Accumulator& from,
            Accumulator& to) {
    to = from;
    for (int i = 0; i < 12; ++i) {
        const Piece p = Piece(i);
        const Bitboard was = before.pieces(colorOf(p), typeOf(p)), is = after.pieces(colorOf(p), typeOf(p));
        for (Bitboard removed = was & ~is; removed;) change(net, to, p, popLowestSquare(removed), -1);
        for (Bitboard added = is & ~was; added;) change(net, to, p, popLowestSquare(added), 1);
    }
}

int outputSum(const Network& net, const Accumulator& acc, Color sideToMove) {
    const __m256i zero = _mm256_setzero_si256(), most = _mm256_set1_epi16(255);
    __m256i sums = zero;  // eight partial sums, 32 bits each
    for (int i = 0; i < 256; i += 16) {
        const std::int16_t* totals = acc.side[i < 128 ? sideToMove : opposite(sideToMove)] + i % 128;
        __m256i v = _mm256_load_si256(reinterpret_cast<const __m256i*>(totals));
        v = _mm256_min_epi16(_mm256_max_epi16(v, zero), most);
        const __m256i weights = _mm256_load_si256(reinterpret_cast<const __m256i*>(net.outputWeights + i));
        // v * weight fits in 16 bits. madd multiplies by v again and adds neighbours in pairs, in 32 bits.
        sums = _mm256_add_epi32(sums, _mm256_madd_epi16(_mm256_mullo_epi16(v, weights), v));
    }
    __m128i four = _mm_add_epi32(_mm256_castsi256_si128(sums), _mm256_extracti128_si256(sums, 1));
    four = _mm_hadd_epi32(four, four);
    return _mm_cvtsi128_si32(_mm_hadd_epi32(four, four));
}

int outputSumPlain(const Network& net, const Accumulator& acc, Color sideToMove) {
    int sum = 0;
    for (int i = 0; i < 256; ++i) {
        const int v = std::clamp<int>(acc.side[i < 128 ? sideToMove : opposite(sideToMove)][i % 128], 0, 255);
        sum += v * v * net.outputWeights[i];
    }
    return sum;
}

int evaluate(const Network& net, const Accumulator& acc, Color sideToMove) {
    // 64 bits, because the step "* 400" can pass 3 billion.
    const std::int64_t output = (outputSum(net, acc, sideToMove) / 255 + net.outputBias) * 400LL / (255 * 64);
    return int(std::clamp<std::int64_t>(output, -(MateBound - 1), MateBound - 1));
}

}  // namespace cb
