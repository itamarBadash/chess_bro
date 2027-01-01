#include "datagen.h"

#include "movegen.h"
#include "shortcuts.h"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <system_error>
#include <utility>

namespace cb {

std::optional<Result> resultByRules(const Position& pos, const std::vector<std::uint64_t>& earlierKeys) {
    MoveList legal;
    generateLegal(pos, legal);
    if (legal.size == 0 && pos.inCheck()) return pos.sideToMove() == White ? Result::BlackWins : Result::WhiteWins;
    if (legal.size == 0 || pos.halfmove() >= 100 || pos.insufficientMaterial() ||
        std::count(earlierKeys.begin(), earlierKeys.end(), pos.key()) >= 2)
        return Result::Draw;
    return std::nullopt;
}

std::optional<Result> resultByScores(const std::vector<int>& scores, int first) {
    const int last = first + int(scores.size()) - 1;  // half-move of the last score
    // Do the last `count` scores, all at half-move `from` or later, meet the condition?
    auto inARow = [&](int count, int from, auto condition) {
        return count <= int(scores.size()) && last - count + 1 >= from &&
               std::all_of(scores.end() - count, scores.end(), condition);
    };
    // ">=" below changes nothing: a mate score is never 0.
    if (isMate(scores.back())) return scores.back() > 0 ? Result::WhiteWins : Result::BlackWins;
    if (inARow(4, 0, [](int score) { return score > 1500; })) return Result::WhiteWins;
    if (inARow(4, 0, [](int score) { return score < -1500; })) return Result::BlackWins;
    if (inARow(10, 80, [](int score) { return std::abs(score) <= 10; })) return Result::Draw;
    if (last >= 399) return Result::Draw;  // the move after this score is the 400th
    return std::nullopt;
}

namespace {

struct Game {
    std::vector<std::string> lines;  // without the result
    Result result;
};

// Nothing if the game ended during its random moves, or if they left one side too far ahead.
std::optional<Game> playGame(SplitMix64& random, std::uint64_t nodes, Table& table, Searcher& searcher) {
    table.clear();
    searcher.newGame();
    Limits limits;
    limits.nodes = nodes;
    const std::atomic<bool> stop = false;

    const std::size_t randomMoves = 8 + random.next() % 2;  // so that both sides get to move first
    Position pos = Position::start();
    std::vector<std::uint64_t> earlierKeys;
    std::vector<int> scores;  // from White's side
    std::vector<std::string> lines;
    std::optional<Result> result;
    while (!(result = resultByRules(pos, earlierKeys))) {
        Move move;
        if (earlierKeys.size() < randomMoves) {
            MoveList legal;
            generateLegal(pos, legal);
            move = legal.moves[random.next() % std::uint64_t(legal.size)];
        } else {
            const SearchResult found = searcher.run(pos, earlierKeys, limits, stop, [](const SearchInfo&) {});
            move = found.best;
            scores.push_back(pos.sideToMove() == White ? found.score : -found.score);
            if (scores.size() == 1 && std::abs(found.score) > 400) return std::nullopt;
            // At depth 0 the search was stopped before it had a score.
            if (found.depth > 0 && !pos.inCheck() && !isNoisy(pos, move) && !isMate(found.score))
                lines.push_back(pos.toFen() + " | " + std::to_string(scores.back()) + " | ");
            result = resultByScores(scores, int(randomMoves));
            if (result) break;
        }
        earlierKeys.push_back(pos.key());
        pos.play(move);
    }
    if (scores.empty()) return std::nullopt;
    return Game{std::move(lines), *result};
}

}  // namespace

bool datagen(std::ostream& data, const DatagenSettings& settings, Table& table, Output& out) {
    using Clock = std::chrono::steady_clock;
    const auto searcher = std::make_unique<Searcher>(table);
    SplitMix64 random{settings.seed};
    std::uint64_t games = 0, positions = 0, results[3] = {};  // in the order of Result
    auto report = [&](const std::string& state) {
        out.line(state + ": " + std::to_string(games) + " games, " + std::to_string(positions) +
                 " positions. White won " + std::to_string(results[0]) + ", drew " + std::to_string(results[1]) +
                 ", lost " + std::to_string(results[2]));
    };

    auto lastReport = Clock::now();
    while (positions < settings.positions) {
        const auto game = playGame(random, settings.nodes, table, *searcher);
        if (!game) continue;
        constexpr const char* ResultText[] = {"1.0\n", "0.5\n", "0.0\n"};
        std::string text;
        for (const std::string& line : game->lines) text += line + ResultText[int(game->result)];
        // In one go, so that a process that is killed loses only the game it was playing.
        data << text << std::flush;
        if (!data) {
            out.line("info string cannot write the data. The disk may be full");
            return false;
        }
        ++games;
        positions += game->lines.size();
        ++results[int(game->result)];
        if (Clock::now() - lastReport >= std::chrono::minutes(1)) {
            report("So far");
            lastReport = Clock::now();
        }
    }
    report("Finished");
    return true;
}

bool datagen(const std::string& file, const DatagenSettings& settings, Table& table, Output& out) {
    // O_EXCL fails if the file exists, even if it appeared just now. std::ios::noreplace would do the same, but always
    // fails on Windows, where the C library does not know it.
    const int created = ::open(file.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (created < 0) {
        const std::string reason = std::generic_category().message(errno);
        out.line("info string cannot create " + file + ": " + reason);
        return false;
    }
    ::close(created);
    std::ofstream data(file, std::ios::app | std::ios::binary);  // binary, for the same line ends on Windows
    return datagen(data, settings, table, out);
}

}  // namespace cb
