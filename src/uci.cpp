#include "uci.h"

#include "bench.h"
#include "datagen.h"
#include "movegen.h"
#include "nnue.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace cb {
namespace {

using Words = std::vector<std::string>;

constexpr int MostHash = 32768;  // MB

Words split(std::string_view line) {
    if (line.ends_with('\r')) line.remove_suffix(1);
    Words words;
    for (std::size_t i = line.find_first_not_of(' '); i != line.npos; i = line.find_first_not_of(' ', i)) {
        const std::size_t end = std::min(line.find(' ', i), line.size());
        words.emplace_back(line.substr(i, end - i));
        i = end;
    }
    return words;
}

// A whole number. One that is too long for 64 bits becomes the largest or the smallest that fits.
std::optional<std::int64_t> readNumber(std::string_view text) {
    std::int64_t value = 0;
    const char* end = text.data() + text.size();
    const auto [stop, problem] = std::from_chars(text.data(), end, value);
    if (stop != end || problem == std::errc::invalid_argument) return std::nullopt;
    if (problem == std::errc::result_out_of_range)
        return text[0] == '-' ? std::numeric_limits<std::int64_t>::min() : std::numeric_limits<std::int64_t>::max();
    return value;
}

std::optional<Move> findMove(const Position& pos, std::string_view text) {
    MoveList moves;
    generateLegal(pos, moves);
    for (int i = 0; i < moves.size; ++i)
        if (toText(moves.moves[i]) == text) return moves.moves[i];
    return std::nullopt;
}

std::string join(Words::const_iterator begin, Words::const_iterator end) {
    std::string text;
    for (auto word = begin; word != end; ++word) text += (word == begin ? "" : " ") + *word;
    return text;
}

std::string lowerCase(std::string text) {
    for (char& c : text) c = char(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

}  // namespace

void Output::line(std::string_view text) {
    const std::lock_guard lock(mutex);
    stream << text << '\n' << std::flush;
}

Limits parseLimits(const Words& words, std::vector<std::string>& problems) {
    Limits limits;
    limits.start = std::chrono::steady_clock::now();
    bool given = false;
    for (std::size_t i = 1; i < words.size(); ++i) {
        const std::string& name = words[i];
        // The number after the name, unless it is missing, bad or below `least`. As a word of its own it is skipped.
        auto number = [&](std::int64_t least) {
            auto value = i + 1 < words.size() ? readNumber(words[i + 1]) : std::nullopt;
            if (value && *value < least) value.reset();
            if (value) given = true;
            else problems.push_back("bad number after " + name);
            return value;
        };
        auto ms = [&] {
            constexpr std::int64_t Most = 1'000'000'000;  // so that no later sum can overflow
            auto value = number(std::numeric_limits<std::int64_t>::min());
            if (value) value = std::clamp(*value, -Most, Most);
            return value;
        };

        if (name == "infinite") {
            limits.infinite = true;
        } else if (name == "wtime") {
            if (const auto time = ms()) limits.timeMs[White] = time;
        } else if (name == "btime") {
            if (const auto time = ms()) limits.timeMs[Black] = time;
        } else if (name == "winc") {
            if (const auto time = ms()) limits.incMs[White] = *time;
        } else if (name == "binc") {
            if (const auto time = ms()) limits.incMs[Black] = *time;
        } else if (name == "movetime") {
            if (const auto time = ms()) limits.moveTimeMs = time;
        } else if (name == "movestogo") {
            // 0 is what some apps send for "not known".
            if (const auto count = number(0))
                limits.movesToGo = int(std::min<std::int64_t>(*count, std::numeric_limits<int>::max()));
        } else if (name == "depth") {
            if (const auto count = number(1)) limits.depth = int(std::min<std::int64_t>(*count, MaxPly - 1));
        } else if (name == "nodes") {
            if (const auto count = number(1)) limits.nodes = std::uint64_t(*count);
        }
    }
    if (!given) limits.infinite = true;
    return limits;
}

std::string infoLine(const SearchInfo& info) {
    std::ostringstream text;
    text << "info depth " << info.depth << " seldepth " << info.selDepth << " score ";
    if (info.score >= MateBound) {
        text << "mate " << (Mate - info.score + 1) / 2;
    } else if (info.score <= -MateBound) {
        text << "mate " << -(Mate + info.score) / 2;
    } else {
        text << "cp " << info.score;
    }
    // nodes * 1000 fits until 18 * 10^15 positions, which takes years of searching.
    const auto ms = std::uint64_t(std::max<std::int64_t>(1, info.timeMs));
    text << " nodes " << info.nodes << " nps " << info.nodes * 1000 / ms << " hashfull " << info.hashFull << " time "
         << info.timeMs << " pv";
    for (const Move m : info.line) text << ' ' << toText(m);
    return text.str();
}

void Uci::run(std::istream& in) {
    for (std::string line; std::getline(in, line);) {
        const Words words = split(line);
        if (!words.empty() && words[0] == "quit") break;
        execute(words);
    }
    endSearch();
}

int Uci::runOnce(std::string_view command) {
    const bool done = execute(split(command));
    if (thread.joinable()) thread.join();  // let a search finish
    return done ? 0 : 1;
}

bool Uci::execute(const Words& words) {
    if (words.empty()) return true;
    const std::string& name = words[0];
    if (name == "position") return setPosition(words);
    if (name == "setoption") return setOption(words);
    if (name == "perft") return showPerft(words);
    if (name == "bench") return runBench(words);
    if (name == "datagen") return runDatagen(words);

    if (name == "uci") {
        out.line("id name chess_bro " CHESS_BRO_VERSION);
        out.line("id author itaba");
        out.line("option name Hash type spin default " + std::to_string(DefaultHash) + " min 1 max " +
                 std::to_string(MostHash));
        out.line("uciok");
    } else if (name == "isready") {
        out.line("readyok");
    } else if (name == "ucinewgame") {
        endSearch();
        searcher->newGame();
        table.clear();
        pos = Position::start();
        earlierKeys.clear();  // only for tidiness: a search from the start position never looks at them
    } else if (name == "stop") {
        requestStop();
    } else if (name == "go") {
        go(words);
    } else if (name == "d") {
        show();
    } else if (name != "quit") {
        return complain("unknown command: " + name);
    }
    return true;
}

bool Uci::complain(const std::string& problem) {
    out.line("info string " + problem);
    return false;
}

bool Uci::setPosition(const Words& words) {
    const auto moves = std::find(words.begin(), words.end(), "moves");
    Position next = Position::start();
    std::vector<std::uint64_t> nextKeys;
    if (words.size() > 1 && words[1] == "fen") {
        std::string error;
        const auto parsed = Position::fromFen(join(words.begin() + 2, moves), error);
        if (!parsed) return complain("bad FEN: " + error);
        next = *parsed;
    } else if (words.size() == 1 || words[1] != "startpos" || moves != words.begin() + 2) {
        return complain("usage: position startpos|fen F [moves ...]");
    }

    if (moves != words.end())
        for (auto word = moves + 1; word != words.end(); ++word) {
            const auto move = findMove(next, *word);
            if (!move) return complain("illegal move: " + *word);
            nextKeys.push_back(next.key());
            next.play(*move);
        }
    pos = next;
    earlierKeys = std::move(nextKeys);
    return true;
}

bool Uci::setOption(const Words& words) {
    endSearch();
    const auto value = std::find(words.begin(), words.end(), "value");
    if (value - words.begin() < 3 || words[1] != "name") return complain("usage: setoption name N value V");
    const std::string name = join(words.begin() + 2, value);
    if (lowerCase(name) != "hash") return complain("unknown option: " + name);
    return setHash(value == words.end() ? "" : join(value + 1, words.end()));
}

bool Uci::setHash(const std::string& value) {
    const std::int64_t megabytes = readNumber(value).value_or(0);
    if (megabytes < 1 || megabytes > MostHash)
        return complain("Hash must be a whole number from 1 to " + std::to_string(MostHash));
    if (!table.resize(std::size_t(megabytes))) return complain("not enough memory for Hash " + value + ", using 16 MB");
    return true;
}

bool Uci::showPerft(const Words& words) {
    endSearch();
    const std::int64_t depth = words.size() > 1 ? readNumber(words[1]).value_or(0) : 0;
    if (depth < 1 || depth > 12) return complain("usage: perft N [fen], with N from 1 to 12");

    Position root = pos;
    if (words.size() > 2) {
        std::string error;
        const auto parsed = Position::fromFen(join(words.begin() + 2, words.end()), error);
        if (!parsed) return complain("bad FEN: " + error);
        root = *parsed;
    }

    const auto begin = std::chrono::steady_clock::now();
    MoveList moves;
    generateLegal(root, moves);
    std::uint64_t total = 0;
    for (int i = 0; i < moves.size; ++i) {
        Position next = root;
        next.play(moves.moves[i]);
        const std::uint64_t count = perft(next, int(depth) - 1);
        out.line(toText(moves.moves[i]) + ": " + std::to_string(count));
        total += count;
    }
    const std::chrono::duration<double> seconds = std::chrono::steady_clock::now() - begin;
    out.line("Total: " + std::to_string(total));
    out.line("Time: " + std::to_string(std::uint64_t(seconds.count() * 1000)) + " ms");
    out.line("Speed: " + std::to_string(std::uint64_t(double(total) / std::max(seconds.count(), 1e-6))) +
             " positions per second");
    return true;
}

bool Uci::runBench(const Words& words) {
    endSearch();
    const std::int64_t depth = words.size() > 1 ? readNumber(words[1]).value_or(0) : BenchDepth;
    if (depth < 1 || depth >= MaxPly) return complain("usage: bench [depth], with a depth from 1 to 127");
    bench(int(depth), table, out);
    return true;
}

bool Uci::runDatagen(const Words& words) {
    endSearch();
    // The number after the name at `i`. Nothing if it is wrong, or so long that readNumber changed it: such a seed
    // would repeat the data of another one.
    auto number = [&](std::size_t i, const char* name, std::int64_t least) {
        const auto value = words[i] == name ? readNumber(words[i + 1]) : std::nullopt;
        return value && *value >= least && *value < std::numeric_limits<std::int64_t>::max() ? value : std::nullopt;
    };
    const bool withNodes = words.size() == 9;
    if ((words.size() == 7 || withNodes) && words[1] == "out") {
        const auto seed = number(3, "seed", 0), positions = number(5, "positions", 1),
                   nodes = withNodes ? number(7, "nodes", 1) : 5000;
        if (seed && positions && nodes)
            return datagen(words[2], {std::uint64_t(*seed), std::uint64_t(*positions), std::uint64_t(*nodes)}, table,
                           out);
    }
    return complain("usage: datagen out FILE seed N positions N [nodes N], with a seed of 0 or more, and at least 1 "
                    "position and node");
}

void Uci::go(const Words& words) {
    std::vector<std::string> problems;
    const Limits limits = parseLimits(words, problems);  // before anything that takes time, as the clock is running
    endSearch();
    stop = false;
    for (const std::string& problem : problems) complain(problem);
    thread = std::thread([this, root = pos, earlier = earlierKeys, limits] {
        const SearchResult result =
            searcher->run(root, earlier, limits, stop, [this](const SearchInfo& info) { out.line(infoLine(info)); });
        if (limits.infinite) stop.wait(false);
        out.line("bestmove " + toText(result.best));
    });
}

void Uci::requestStop() {
    stop = true;
    stop.notify_all();
}

void Uci::endSearch() {
    requestStop();
    if (thread.joinable()) thread.join();
}

void Uci::show() {
    const auto acc = std::make_unique<Accumulator>();
    refresh(netData, pos, *acc);
    std::ostringstream text;
    for (int rank = 7; rank >= 0; --rank)
        for (int file = 0; file < 8; ++file) {
            const Piece p = pos.pieceOn(rank * 8 + file);
            text << (p == NoPiece ? '.' : "PNBRQKpnbrqk"[p]) << (file < 7 ? ' ' : '\n');
        }
    text << "FEN: " << pos.toFen() << "\nFingerprint: " << std::hex << pos.key() << std::dec
         << "\nEvaluation: " << evaluate(netData, *acc, pos.sideToMove());
    out.line(text.str());
}

}  // namespace cb
