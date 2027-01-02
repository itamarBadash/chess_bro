#pragma once

#include "moveorder.h"
#include "nnue.h"
#include "position.h"
#include "table.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace cb {

// Times are in milliseconds, and must be from -10^18 to 10^18, so that the time budget cannot overflow.
// Any depth, node count and movesToGo is safe. `infinite` changes nothing here: it only tells UCI when to answer.
struct Limits {
    std::optional<std::int64_t> timeMs[2];
    std::int64_t incMs[2] = {0, 0};
    int movesToGo = 0;
    std::optional<std::int64_t> moveTimeMs;
    int depth = 0;            // 0 = no limit
    std::uint64_t nodes = 0;  // 0 = no limit
    bool infinite = false;
    std::chrono::steady_clock::time_point start;  // when the command arrived; set it whenever there is a time limit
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

// Tests turn these off.
struct Features {
    bool table = true, zeroWindow = true, shortcuts = true;
};

struct Frame {
    Move line[MaxPly + 1];  // best line from here
    int lineLength;
    Move current;     // being searched here, or "no move" for a pass
    Piece piece;      // that `current` moves
    int staticEval;   // for the side to move, or NoScore in check
    Move killers[2];  // the last two quiet moves that ended a node at this half-move, newest first
};

// Large, so always keep it on the heap.
class Searcher {
public:
    explicit Searcher(Table& sharedTable, Features enabled = {}) : table(sharedTable), features(enabled) {}
    SearchResult run(const Position& root, std::vector<std::uint64_t> earlierKeys, const Limits& limits,
                     const std::atomic<bool>& stop, const InfoCallback& onInfo);
    void newGame();  // clears move-ordering memory

private:
    friend struct Inside;  // for tests
    // With `without`, looks if any other move beats alpha. Then the result is not about the position, so Table never
    // sees it.
    int search(const Position& pos, int depth, int alpha, int beta, int ply, Move without = {});
    int quiesce(const Position& pos, int alpha, int beta, int ply);
    std::int64_t elapsedMs() const;
    void enterNode(const Position& pos, int ply);
    bool isDraw(const Position& pos, int ply) const;
    void recordMove(Move m, int ply);  // the best line is now `m`, then the best line after it
    // How well quiet moves did after the move `back` half-moves before this node. Null if that was a pass, or before
    // the root.
    FollowUps* followUps(int ply, int back);
    // Remembers that the last of these quiet moves just ended a node, and that the ones before it did not.
    void recordCutoff(const Position& pos, const MoveList& quiets, int depth, int ply);
    int evaluateHere(const Position& pos, int ply) const;  // needs accumulators[ply]
    std::optional<TableHit> probe(const Position& pos, int ply) const;
    // For a node that is complete. `alpha` is the one it started with, and `best` its score.
    void store(const Position& pos, int depth, int alpha, int beta, int ply, int best, int eval);

    Table& table;
    const Features features;
    const Network* net = &netData;    // tests use an invented one
    Frame frames[MaxPly + 1];         // one per half-move
    Accumulator accumulators[MaxPly + 1];  // for the net, one per half-move too
    History history{};                // kept from search to search, until newGame()
    ContinuationHistory continuation{};  // this too
    std::vector<std::uint64_t> keys;  // of the game's earlier positions, then one per half-move from the root
    int rootIndex;                    // where the root is in `keys`
    Move rootBest;                    // from the previous depth, to try first
    std::uint64_t nodes, nodeLimit;
    int rootDepth;        // of the search that is running now
    int selDepth;         // deepest half-move reached
    std::int64_t hardMs;  // stop in the middle once this much time has passed
    std::chrono::steady_clock::time_point start;
    const std::atomic<bool>* stopRequest;
    bool stopped;         // set once a limit is reached: every score is then meaningless
};

}  // namespace cb
