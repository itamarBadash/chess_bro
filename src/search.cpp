#include "search.h"

#include "evaluate.h"
#include "movegen.h"

#include <algorithm>

namespace cb {

SearchResult Searcher::run(const Position& root, std::vector<std::uint64_t>, const Limits& limits,
                           const std::atomic<bool>&, const InfoCallback& onInfo) {
    nodes = 0;
    selDepth = 0;
    MoveList legal;
    generateLegal(root, legal);
    if (legal.size == 0) return {Move{}, root.inCheck() ? -Mate : 0, 0, 0};

    SearchResult result{legal.moves[0], 0, 0, 0};
    const int maxDepth = limits.depth > 0 ? std::min(limits.depth, MaxPly - 1) : MaxPly - 1;
    for (int depth = 1; depth <= maxDepth; ++depth) {
        const int score = search(root, depth, -Infinite, Infinite, 0);
        const Frame& frame = frames[0];
        result = {frame.line[0], score, depth, nodes};
        const auto time = std::chrono::steady_clock::now() - limits.start;
        onInfo({depth, selDepth, score, nodes, std::chrono::duration_cast<std::chrono::milliseconds>(time).count(), 0,
                {frame.line, frame.line + frame.lineLength}});
    }
    return result;
}

int Searcher::search(const Position& pos, int depth, int alpha, int beta, int ply) {
    Frame& frame = frames[ply];
    frame.lineLength = 0;
    selDepth = std::max(selDepth, ply);
    if (depth <= 0) return evaluate(pos);

    ++nodes;
    if (ply >= MaxPly) return evaluate(pos);

    MoveList moves;
    generate(pos, Gen::All, moves);
    int best = -Infinite;
    for (int i = 0; i < moves.size; ++i) {
        const Move m = moves.moves[i];
        Position next = pos;
        if (!next.play(m)) continue;
        const int score = -search(next, depth - 1, -beta, -alpha, ply + 1);
        if (score <= best) continue;
        best = score;
        if (score <= alpha) continue;
        alpha = score;
        const Frame& child = frames[ply + 1];
        frame.line[0] = m;
        std::copy_n(child.line, child.lineLength, frame.line + 1);
        frame.lineLength = child.lineLength + 1;
        if (alpha >= beta) break;
    }
    if (best == -Infinite) return pos.inCheck() ? -Mate + ply : 0;  // no legal move
    return best;
}

}  // namespace cb
