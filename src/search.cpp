#include "search.h"

#include "evaluate.h"
#include "movegen.h"

#include <algorithm>
#include <utility>

namespace cb {

SearchResult Searcher::run(const Position& root, std::vector<std::uint64_t> earlierKeys, const Limits& limits,
                           const std::atomic<bool>&, const InfoCallback& onInfo) {
    keys = std::move(earlierKeys);
    rootIndex = int(keys.size());
    keys.resize(keys.size() + MaxPly + 1);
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

void Searcher::enterNode(const Position& pos, int ply) {
    ++nodes;
    selDepth = std::max(selDepth, ply);
    frames[ply].lineLength = 0;
    keys[rootIndex + ply] = pos.key();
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
    if (ply > 0 && isDraw(pos, ply)) return 0;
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
    if (isDraw(pos, ply)) return 0;
    if (ply >= MaxPly) return evaluate(pos);

    const bool inCheck = pos.inCheck();
    int best = -Infinite;
    if (!inCheck) {
        best = evaluate(pos);  // the side to move can usually do at least this well with a quiet move
        if (best >= beta) return best;
        alpha = std::max(alpha, best);
    }

    MoveList moves;
    generate(pos, inCheck ? Gen::All : Gen::Noisy, moves);
    for (int i = 0; i < moves.size; ++i) {
        const Move m = moves.moves[i];
        Position next = pos;
        if (!next.play(m)) continue;
        const int score = -quiesce(next, -beta, -alpha, ply + 1);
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
