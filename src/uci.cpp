#include "uci.h"

#include "evaluate.h"
#include "movegen.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace cb {
namespace {

using Words = std::vector<std::string>;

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

}  // namespace

void Output::line(std::string_view text) {
    const std::lock_guard lock(mutex);
    stream << text << '\n' << std::flush;
}

void Uci::run(std::istream& in) {
    for (std::string line; std::getline(in, line);) {
        const Words words = split(line);
        if (!words.empty() && words[0] == "quit") return;
        execute(words);
    }
}

int Uci::runOnce(std::string_view command) { return execute(split(command)) ? 0 : 1; }

bool Uci::execute(const Words& words) {
    if (words.empty()) return true;
    const std::string& name = words[0];
    if (name == "position") return setPosition(words);
    if (name == "setoption") return setOption(words);
    if (name == "perft") return showPerft(words);

    if (name == "uci") {
        out.line("id name chess_bro " CHESS_BRO_VERSION);
        out.line("id author itaba");
        out.line("uciok");
    } else if (name == "isready") {
        out.line("readyok");
    } else if (name == "ucinewgame") {
        pos = Position::start();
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
            next.play(*move);
        }
    pos = next;
    return true;
}

bool Uci::setOption(const Words& words) {
    const auto value = std::find(words.begin(), words.end(), "value");
    if (value - words.begin() < 3 || words[1] != "name") return complain("usage: setoption name N value V");
    return complain("unknown option: " + join(words.begin() + 2, value));  // there are none until stage 4
}

bool Uci::showPerft(const Words& words) {
    int depth = 0;
    if (words.size() > 1) {
        const char* end = words[1].data() + words[1].size();
        const auto [stop, problem] = std::from_chars(words[1].data(), end, depth);
        if (problem != std::errc{} || stop != end) depth = 0;
    }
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
        const std::uint64_t count = perft(next, depth - 1);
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

void Uci::show() {
    std::ostringstream text;
    for (int rank = 7; rank >= 0; --rank)
        for (int file = 0; file < 8; ++file) {
            const Piece p = pos.pieceOn(rank * 8 + file);
            text << (p == NoPiece ? '.' : "PNBRQKpnbrqk"[p]) << (file < 7 ? ' ' : '\n');
        }
    text << "FEN: " << pos.toFen() << "\nFingerprint: " << std::hex << pos.key() << std::dec
         << "\nEvaluation: " << evaluate(pos);
    out.line(text.str());
}

}  // namespace cb
