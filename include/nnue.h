#pragma once

#include "position.h"

#include <cstdint>

namespace cb {

// The file nets/net.bin, exactly as the trainer writes it.
struct alignas(64) Network {
    std::int16_t inputWeights[768][128];  // scaled by 255
    std::int16_t inputBias[128];          // scaled by 255
    std::int16_t outputWeights[256];      // scaled by 64: ours, then theirs
    std::int16_t outputBias;              // scaled by 255 * 64
};
static_assert(sizeof(Network) == 197440);

extern "C" const Network netData;  // nets/net.bin, which net_data.cpp builds into the program

// Both structs need 64-byte alignment, so they are never local variables: GCC on Windows may misalign the stack.
struct alignas(64) Accumulator {
    std::int16_t side[2][128];  // White's view, Black's view
};

void refresh(const Network& net, const Position& pos, Accumulator& out);
// `from` holds the totals of `before`, and `to` gets those of `after`.
void update(const Network& net, const Position& before, const Position& after, const Accumulator& from,
            Accumulator& to);
int evaluate(const Network& net, const Accumulator& acc, Color sideToMove);

// The sum inside evaluate: each total, limited to 0..255 and squared, times its weight.
// The plain version is there only so that tests can check the AVX2 one.
int outputSum(const Network& net, const Accumulator& acc, Color sideToMove);
int outputSumPlain(const Network& net, const Accumulator& acc, Color sideToMove);

}  // namespace cb
