#pragma once

#include "position.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace cb {

struct Limits {
    std::optional<std::int64_t> timeMs[2];
    std::int64_t incMs[2] = {0, 0};
    int movesToGo = 0;
    std::optional<std::int64_t> moveTimeMs;
    int depth = 0;            // 0 = no limit
    std::uint64_t nodes = 0;  // 0 = no limit
    bool infinite = false;
    std::chrono::steady_clock::time_point start;  // when the command arrived
};
struct SearchInfo {
    int depth, selDepth, score;
    std::uint64_t nodes;
    std::int64_t timeMs;
    int hashFull;
    std::vector<Move> line;
};
struct SearchResult {
    Move best;
    int score;
    int depth;
    std::uint64_t nodes;
};
using InfoCallback = std::function<void(const SearchInfo&)>;

struct Frame {
    Move line[MaxPly + 1];  // best line from here
    int lineLength;
};

// Large, so always keep it on the heap.
class Searcher {
public:
    SearchResult run(const Position& root, std::vector<std::uint64_t> earlierKeys, const Limits& limits,
                     const std::atomic<bool>& stop, const InfoCallback& onInfo);
    void newGame() {}  // clears move-ordering memory

private:
    int search(const Position& pos, int depth, int alpha, int beta, int ply);
    int quiesce(const Position& pos, int alpha, int beta, int ply);
    void enterNode(const Position& pos, int ply);
    bool isDraw(const Position& pos, int ply) const;
    void recordMove(Move m, int ply);  // the best line is now `m`, then the best line after it

    Frame frames[MaxPly + 1];         // one per half-move
    std::vector<std::uint64_t> keys;  // of the game's earlier positions, then one per half-move from the root
    int rootIndex;                    // where the root is in `keys`
    std::uint64_t nodes;
    int selDepth;  // deepest half-move reached
};

}  // namespace cb
