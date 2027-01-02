#include "search.h"

#include "movegen.h"
#include "moveorder.h"
#include "shortcuts.h"
#include "timebudget.h"

#include <algorithm>
#include <cstring>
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

// Does the hit settle this node? Never on the main line, where the window is wider than one point, so never at the root
// either. Close to the 50-move limit old scores are not trusted, because the key says nothing about that count.
bool settles(const TableHit& hit, const Position& pos, int depth, int alpha, int beta) {
    return beta - alpha == 1 && hit.depth >= depth && pos.halfmove() < 90 &&
           hit.bound != (hit.score >= beta ? Bound::Upper : Bound::Lower);
}

}  // namespace

SearchResult Searcher::run(const Position& root, std::vector<std::uint64_t> earlierKeys, const Limits& limits,
                           const std::atomic<bool>& stop, const InfoCallback& onInfo) {
    keys = std::move(earlierKeys);
    rootIndex = int(keys.size());
    keys.resize(keys.size() + MaxPly + 1);
    nodes = 0;
    nodeLimit = limits.nodes > 0 ? limits.nodes : std::numeric_limits<std::uint64_t>::max();
    selDepth = 0;
    const Budget budget = budgetFor(limits, root.sideToMove());
    hardMs = budget.hardMs;
    start = limits.start;
    stopRequest = &stop;
    stopped = false;
    table.newSearch();
    rootBest = Move{};
    for (Frame& frame : frames) frame.killers[0] = frame.killers[1] = Move{};
    for (auto& side : history)
        for (auto& from : side)
            for (std::int16_t& value : from) value /= 2;
    for (auto& piece : continuation)
        for (auto& to : piece)
            for (auto& nextPiece : to)
                for (std::int16_t& value : nextPiece) value /= 2;
    MoveList legal;
    generateLegal(root, legal);
    if (legal.size == 0) return {Move{}, root.inCheck() ? -Mate : 0, 0, 0};

    refresh(*net, root, accumulators[0]);
    SearchResult result{legal.moves[0], 0, 0, 0};
    const int maxDepth = limits.depth > 0 ? std::min(limits.depth, MaxPly - 1) : MaxPly - 1;
    for (int depth = 1; depth <= maxDepth; ++depth) {
        rootDepth = depth;
        Window window = features.shortcuts ? firstWindow(depth, result.score) : FullWindow;
        int score = search(root, depth, window.alpha, window.beta, 0);
        while (!stopped && (score <= window.alpha || score >= window.beta)) {
            window = widened(window, score);
            score = search(root, depth, window.alpha, window.beta, 0);
        }
        if (stopped) break;  // discard this depth
        const Frame& frame = frames[0];
        rootBest = frame.line[0];
        result = {rootBest, score, depth, nodes};
        onInfo({depth, selDepth, score, nodes, elapsedMs(), table.hashFull(),
                {frame.line, frame.line + frame.lineLength}});
        if (elapsedMs() >= budget.softMs) break;  // no test can hit the exact millisecond where ">" differs
    }
    result.nodes = nodes;
    return result;
}

void Searcher::newGame() {
    std::memset(history, 0, sizeof history);
    std::memset(continuation, 0, sizeof continuation);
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

FollowUps* Searcher::followUps(int ply, int back) {
    if (ply < back) return nullptr;
    const Frame& earlier = frames[ply - back];
    return earlier.current == Move{} ? nullptr : &continuation[earlier.piece][earlier.current.to()];
}

void Searcher::recordCutoff(const Position& pos, const MoveList& quiets, int depth, int ply) {
    const Move best = quiets.moves[quiets.size - 1];
    Move(&killers)[2] = frames[ply].killers;
    if (best != killers[0]) {
        killers[1] = killers[0];
        killers[0] = best;
    }
    for (int i = 0; i < quiets.size; ++i) {
        const Move m = quiets.moves[i];
        const int bonus = m == best ? historyBonus(depth) : -historyBonus(depth);
        updateHistory(history[pos.sideToMove()][m.from()][m.to()], bonus);
        for (FollowUps* part : {followUps(ply, 1), followUps(ply, 2)})
            if (part) updateHistory((*part)[pos.pieceOn(m.from())][m.to()], bonus);
    }
}

int Searcher::evaluateHere(const Position& pos, int ply) const {
    return evaluate(*net, accumulators[ply], pos.sideToMove());
}

std::optional<TableHit> Searcher::probe(const Position& pos, int ply) const {
    return features.table ? table.probe(pos.key(), ply) : std::nullopt;
}

void Searcher::store(const Position& pos, int depth, int alpha, int beta, int ply, int best, int eval) {
    if (!features.table) return;
    const Frame& frame = frames[ply];
    const Move m = frame.lineLength > 0 ? frame.line[0] : Move{};  // none if nothing raised alpha
    const Bound bound = best >= beta ? Bound::Lower : best > alpha ? Bound::Exact : Bound::Upper;
    table.store(pos.key(), ply, m, best, eval, depth, bound);
}

int Searcher::search(const Position& pos, int depth, int alpha, int beta, int ply, Move without) {
    const bool inCheck = pos.inCheck();
    const bool whole = without == Move{};  // all moves
    if (features.shortcuts && inCheck && whole) depth = depthInCheck(depth, ply, rootDepth);
    if (depth <= 0) return quiesce(pos, alpha, beta, ply);

    enterNode(pos, ply);
    if (stopped) return 0;
    if (ply > 0 && isDraw(pos, ply)) return 0;
    if (ply >= MaxPly) return evaluateHere(pos, ply);

    const auto hit = probe(pos, ply);
    if (whole && hit && settles(*hit, pos, depth, alpha, beta)) return hit->score;
    const int eval = inCheck ? NoScore : hit ? hit->eval : evaluateHere(pos, ply);
    const bool shortcuts = features.shortcuts && allowsShortcuts(inCheck, alpha, beta);
    frames[ply].staticEval = eval;
    const bool improving = isImproving(eval, ply >= 2 ? frames[ply - 2].staticEval : NoScore);
    if (whole && shortcuts && farAhead(depth, eval, beta, improving)) return eval;
    if (whole && shortcuts && triesPass(pos, depth, eval, beta, frames[ply - 1].current == Move{})) {
        Position next = pos;
        next.playNull();
        accumulators[ply + 1] = accumulators[ply];  // the same pieces
        frames[ply].current = Move{};
        const int score = -search(next, depthAfterPass(depth), -beta, -alpha, ply + 1);
        if (stopped) return 0;
        if (score >= beta) return isMate(score) ? beta : score;  // no real line proves this mate
    }
    const Move known = hit ? hit->move : Move{};
    if (features.shortcuts && ply > 0 && bestUnknown(depth, known, inCheck, alpha, beta)) --depth;

    Move singular{};
    if (whole && features.shortcuts && hit && maybeSingular(*hit, depth, ply, rootDepth)) {
        const int limit = singularLimit(hit->score, depth);
        const int others = search(pos, singularDepth(depth), limit - 1, limit, ply, known);
        if (stopped) return 0;
        frames[ply].lineLength = 0;  // that search left its own best line there
        if (others < limit) singular = known;
        else if (shortcuts && limit >= beta) return limit;  // two moves are good enough
    }

    const int oldAlpha = alpha;
    const bool mainLine = beta - alpha > 1;

    MoveList moves;
    generate(pos, Gen::All, moves);
    int scores[256];
    const Move first = ply == 0 && rootBest != Move{} ? rootBest : known;
    const Move(&killers)[2] = frames[ply].killers;
    scoreMoves(pos, moves, first, killers, history, {followUps(ply, 1), followUps(ply, 2)}, scores);
    MoveList quiets;  // searched so far
    int moveNumber = 0;
    int best = -Infinite;
    for (int i = 0; i < moves.size; ++i) {
        const Move m = pickMove(moves, scores, i);
        if (m == without) continue;
        const bool quiet = !isNoisy(pos, m);
        if (shortcuts && quiet &&
            (tooLate(depth, quiets.size, best, improving) || tooFarBehind(depth, eval, alpha, best)))
            continue;  // losing captures may still come
        if (shortcuts && losesTooMuch(pos, m, quiet, depth, best)) continue;
        Position next = pos;
        if (!next.play(m)) continue;
        update(*net, pos, next, accumulators[ply], accumulators[ply + 1]);
        frames[ply].current = m;
        frames[ply].piece = pos.pieceOn(m.from());
        ++moveNumber;
        // After the first legal move, a window of one point is enough to see that a move is not better. If it is
        // better, and does not end this node, the full window finds its real score. That never happens if our own
        // window is one point wide. A late quiet move gets less depth at first, and all of it if it is better.
        int score = 0;
        bool full = !features.zeroWindow || best == -Infinite;
        if (!full) {
            int nextDepth = depth - 1;
            if (features.shortcuts && quiet && allowsReduction(inCheck, alpha, beta, best))
                nextDepth = depthAfterQuiet(depth, moveNumber, mainLine, m == killers[0] || m == killers[1],
                                            history[pos.sideToMove()][m.from()][m.to()]);
            score = -search(next, nextDepth, -alpha - 1, -alpha, ply + 1);
            if (stopped) return 0;
            if (nextDepth < depth - 1 && score > alpha) {
                score = -search(next, depth - 1, -alpha - 1, -alpha, ply + 1);
                if (stopped) return 0;
            }
            full = score > alpha && score < beta;
        }
        if (full) {
            score = -search(next, m == singular ? depth : depth - 1, -beta, -alpha, ply + 1);
            if (stopped) return 0;
        }
        if (quiet) quiets.add(m);
        // "<" would change nothing in the first of the next two tests, as a score equal to `best` never beats `alpha`.
        // In the second it would record a move that is no better than what we had, and Table would keep it.
        if (score <= best) continue;
        best = score;
        if (score <= alpha) continue;
        alpha = score;
        recordMove(m, ply);
        if (alpha >= beta) {
            if (quiet) recordCutoff(pos, quiets, depth, ply);
            break;
        }
    }
    if (!whole) return best == -Infinite ? alpha : best;
    if (best == -Infinite) best = inCheck ? -Mate + ply : 0;  // no legal move
    store(pos, depth, oldAlpha, beta, ply, best, eval);
    return best;
}

// Follows captures and queen promotions, and every way out of check, until the position is quiet enough to judge.
// Does not notice stalemate.
int Searcher::quiesce(const Position& pos, int alpha, int beta, int ply) {
    enterNode(pos, ply);
    if (stopped) return 0;
    if (isDraw(pos, ply)) return 0;
    if (ply >= MaxPly) return evaluateHere(pos, ply);

    const auto hit = probe(pos, ply);
    if (hit && settles(*hit, pos, 0, alpha, beta)) return hit->score;
    const bool inCheck = pos.inCheck();
    const int eval = inCheck ? NoScore : hit ? hit->eval : evaluateHere(pos, ply);
    const int oldAlpha = alpha;
    int best = -Infinite;
    if (!inCheck) {
        best = eval;  // the side to move can usually do at least this well with a quiet move
        if (best >= beta) {
            store(pos, 0, oldAlpha, beta, ply, best, eval);
            return best;
        }
        alpha = std::max(alpha, best);
    }

    MoveList moves;
    generate(pos, inCheck ? Gen::All : Gen::Noisy, moves);
    int scores[256];
    scoreMoves(pos, moves, hit ? hit->move : Move{}, {}, history, {}, scores);
    for (int i = 0; i < moves.size; ++i) {
        const Move m = pickMove(moves, scores, i);
        // Only noisy moves that lose material are left. One that Table suggests came first, and was searched.
        // "<=" would be the same: a noisy move never has a score of 0.
        if (features.shortcuts && !inCheck && scores[i] < 0) break;
        Position next = pos;
        if (!next.play(m)) continue;
        update(*net, pos, next, accumulators[ply], accumulators[ply + 1]);
        const int score = -quiesce(next, -beta, -alpha, ply + 1);
        if (stopped) return 0;
        // About "<" in the next two tests, see search().
        if (score <= best) continue;
        best = score;
        if (score <= alpha) continue;
        alpha = score;
        recordMove(m, ply);
        if (alpha >= beta) break;
    }
    if (best == -Infinite) best = -Mate + ply;  // in check with no legal move
    store(pos, 0, oldAlpha, beta, ply, best, eval);
    return best;
}

}  // namespace cb
