#include "search.h"

#include "evaluate.h"
#include "movegen.h"
#include "moveorder.h"
#include "timebudget.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace cb {
namespace {

// Whichever limits were given, the shortest one counts.
Budget budgetFor(const Limits& limits, Color us) {
    constexpr std::int64_t Never = std::numeric_limits<std::int64_t>::max();
    Budget budget{Never, Never};
    if (limits.moveTimeMs) budget = moveTimeBudget(*limits.moveTimeMs);
    if (limits.timeMs[us]) {
        const Budget clock = timeBudget(*limits.timeMs[us], limits.incMs[us], limits.movesToGo);
        budget = {std::min(budget.softMs, clock.softMs), std::min(budget.hardMs, clock.hardMs)};
    }
    return budget;
}

}  // namespace

SearchResult Searcher::run(const Position& root, std::vector<std::uint64_t> earlierKeys, const Limits& limits,
                           const std::atomic<bool>& stop, const InfoCallback& onInfo) {
    keys = std::move(earlierKeys);
    rootIndex = int(keys.size());
    keys.resize(keys.size() + MaxPly + 1);  // no line gets long enough to test the size before task 4.2
    nodes = 0;
    nodeLimit = limits.nodes > 0 ? limits.nodes : std::numeric_limits<std::uint64_t>::max();
    selDepth = 0;
    const Budget budget = budgetFor(limits, root.sideToMove());
    hardMs = budget.hardMs;
    start = limits.start;
    stopRequest = &stop;
    stopped = false;
    rootBest = Move{};
    MoveList legal;
    generateLegal(root, legal);
    if (legal.size == 0) return {Move{}, root.inCheck() ? -Mate : 0, 0, 0};

    SearchResult result{legal.moves[0], 0, 0, 0};
    const int maxDepth = limits.depth > 0 ? std::min(limits.depth, MaxPly - 1) : MaxPly - 1;
    for (int depth = 1; depth <= maxDepth; ++depth) {
        const int score = search(root, depth, -Infinite, Infinite, 0);
        if (stopped) break;  // discard this depth
        const Frame& frame = frames[0];
        rootBest = frame.line[0];
        result = {rootBest, score, depth, nodes};
        onInfo({depth, selDepth, score, nodes, elapsedMs(), 0, {frame.line, frame.line + frame.lineLength}});
        if (elapsedMs() >= budget.softMs) break;  // no test can hit the exact millisecond where ">" differs
    }
    result.nodes = nodes;
    return result;
}

std::int64_t Searcher::elapsedMs() const {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now() - start).count();
}

void Searcher::enterNode(const Position& pos, int ply) {
    ++nodes;
    selDepth = std::max(selDepth, ply);
    frames[ply].lineLength = 0;
    keys[rootIndex + ply] = pos.key();
    if (nodes >= nodeLimit) stopped = true;
    // ">" differs only in one exact millisecond, as for the soft limit.
    if (nodes % 2048 == 0 && (*stopRequest || elapsedMs() >= hardMs)) stopped = true;
}

bool Searcher::isDraw(const Position& pos, int ply) const {
    if (pos.insufficientMaterial()) return true;
    if (pos.halfmove() >= 100) {
        MoveList legal;
        if (pos.inCheck()) generateLegal(pos, legal);
        if (!pos.inCheck() || legal.size > 0) return true;  // checkmate comes first
    }
    const int here = rootIndex + ply;
    int beforeRoot = 0;
    for (int back = 4; back <= std::min(pos.halfmove(), here); back += 2) {
        if (keys[here - back] != pos.key()) continue;
        if (back <= ply || ++beforeRoot == 2) return true;  // once is enough from the root on
    }
    return false;
}

void Searcher::recordMove(Move m, int ply) {
    Frame& frame = frames[ply];
    const Frame& child = frames[ply + 1];
    frame.line[0] = m;
    std::copy_n(child.line, child.lineLength, frame.line + 1);
    frame.lineLength = child.lineLength + 1;
}

int Searcher::search(const Position& pos, int depth, int alpha, int beta, int ply) {
    if (depth <= 0) return quiesce(pos, alpha, beta, ply);

    enterNode(pos, ply);
    if (stopped) return 0;
    if (ply > 0 && isDraw(pos, ply)) return 0;
    if (ply >= MaxPly) return evaluate(pos);  // out of reach until extensions: the depth limit is MaxPly - 1

    MoveList moves;
    generate(pos, Gen::All, moves);
    int scores[256];
    scoreMoves(pos, moves, ply == 0 ? rootBest : Move{}, scores);
    int best = -Infinite;
    for (int i = 0; i < moves.size; ++i) {
        const Move m = pickMove(moves, scores, i);
        Position next = pos;
        if (!next.play(m)) continue;
        const int score = -search(next, depth - 1, -beta, -alpha, ply + 1);
        if (stopped) return 0;
        // "<" would change nothing in the next two tests. A score equal to `best` never beats `alpha`. One equal to
        // `alpha` leaves it as it was. The parent may then copy this line, but it ends at `beta`, so its own line is
        // not used.
        if (score <= best) continue;
        best = score;
        if (score <= alpha) continue;
        alpha = score;
        recordMove(m, ply);
        if (alpha >= beta) break;
    }
    if (best == -Infinite) return pos.inCheck() ? -Mate + ply : 0;  // no legal move
    return best;
}

// Follows captures and queen promotions, and every way out of check, until the position is quiet enough to judge.
// Does not notice stalemate.
int Searcher::quiesce(const Position& pos, int alpha, int beta, int ply) {
    enterNode(pos, ply);
    if (stopped) return 0;
    if (isDraw(pos, ply)) return 0;
    if (ply >= MaxPly) return evaluate(pos);  // tested in task 4.2: no line gets this long without Table

    const bool inCheck = pos.inCheck();
    int best = -Infinite;
    if (!inCheck) {
        best = evaluate(pos);  // the side to move can usually do at least this well with a quiet move
        if (best >= beta) return best;
        alpha = std::max(alpha, best);
    }

    MoveList moves;
    generate(pos, inCheck ? Gen::All : Gen::Noisy, moves);
    int scores[256];
    scoreMoves(pos, moves, Move{}, scores);
    for (int i = 0; i < moves.size; ++i) {
        const Move m = pickMove(moves, scores, i);
        Position next = pos;
        if (!next.play(m)) continue;
        const int score = -quiesce(next, -beta, -alpha, ply + 1);
        if (stopped) return 0;
        // "<" would change nothing in the next two tests, as in search().
        if (score <= best) continue;
        best = score;
        if (score <= alpha) continue;
        alpha = score;
        recordMove(m, ply);
        if (alpha >= beta) break;
    }
    if (best == -Infinite) return -Mate + ply;  // in check with no legal move
    return best;
}

}  // namespace cb
