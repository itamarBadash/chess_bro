#include "movegen.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

using namespace cb;

static int fail(std::string_view message) {
    std::cerr << "chess_bro: " << message << '\n';
    return 1;
}

int main(int argc, char** argv) {
    if (argc < 3 || std::string_view(argv[1]) != "perft") return fail("usage: chess_bro perft N [fen]");

    const std::string_view number = argv[2];
    const char* numberEnd = number.data() + number.size();
    int depth = 0;
    const auto [stop, problem] = std::from_chars(number.data(), numberEnd, depth);
    if (problem != std::errc{} || stop != numberEnd || depth < 1 || depth > 12)
        return fail("N must be a whole number from 1 to 12");

    // The FEN may be one quoted argument or several words.
    std::string fen, error;
    for (int i = 3; i < argc; ++i) fen.append(argv[i]).append(" ");
    const std::optional<Position> pos = argc > 3 ? Position::fromFen(fen, error) : Position::start();
    if (!pos) return fail("bad FEN: " + error);

    const auto begin = std::chrono::steady_clock::now();
    MoveList moves;
    generateLegal(*pos, moves);
    std::uint64_t total = 0;
    for (int i = 0; i < moves.size; ++i) {
        Position next = *pos;
        next.play(moves.moves[i]);
        const std::uint64_t count = perft(next, depth - 1);
        std::cout << toText(moves.moves[i]) << ": " << count << '\n';
        total += count;
    }
    const std::chrono::duration<double> seconds = std::chrono::steady_clock::now() - begin;
    std::cout << "Total: " << total << "\nTime: " << std::uint64_t(seconds.count() * 1000)
              << " ms\nSpeed: " << std::uint64_t(double(total) / std::max(seconds.count(), 1e-6))
              << " positions per second\n";
}
