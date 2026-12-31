#include "bench.h"
#include "uci.h"

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <sstream>
#include <string>

using namespace cb;

TEST_SUITE_BEGIN("bench");

// Everything the engine prints for this input.
static std::string replies(const std::string& input) {
    std::istringstream in(input);
    std::ostringstream os;
    Output out(os);
    Table table(1);
    Uci(table, out).run(in);
    return os.str();
}

TEST_CASE("bench returns the same total twice, and prints it with the speed") {
    std::ostringstream os;
    Output out(os);
    Table table(1);
    const auto begin = std::chrono::steady_clock::now();
    const std::uint64_t total = bench(2, table, out);
    const std::chrono::duration<double> atMost = std::chrono::steady_clock::now() - begin;

    const std::string text = os.str(), bothLines = "Bench: " + std::to_string(total) + "\nSpeed: ";
    REQUIRE(text.starts_with(bothLines));
    REQUIRE(text.ends_with('\n'));
    const std::string speed = text.substr(bothLines.size(), text.size() - bothLines.size() - 1);
    REQUIRE(speed.find_first_not_of("0123456789") == std::string::npos);
    CHECK(std::stoull(speed) >= std::uint64_t(double(total) / atMost.count()));

    CHECK(bench(2, table, out) == total);
    CHECK(bench(1, table, out) < total);
}

TEST_CASE("bench adds up all its positions") {
    // More than the first and the last one together
    Limits limits;
    limits.depth = 2;
    const std::atomic<bool> stop = false;
    std::string error;
    Table table(1);
    std::uint64_t both = 0;
    for (const char* fen : {"rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
                            "3r2k1/pp3pp1/2p1n2p/4P3/1P3P2/P3B1P1/6KP/3R4 w - - 0 28"})
        both += std::make_unique<Searcher>(table)
                    ->run(Position::fromFen(fen, error).value(), {}, limits, stop, [](const SearchInfo&) {})
                    .nodes;
    std::ostringstream os;
    Output out(os);
    CHECK(bench(2, table, out) > both);
}

TEST_CASE("bench gives the same total after other searches, and ends a search that is running") {
    std::ostringstream os;
    Output out(os);
    Table table(1);
    const std::string line = "Bench: " + std::to_string(bench(3, table, out)) + '\n';

    const std::string text = replies("bench 3\n"
                                     "position startpos moves e2e4 c7c5\ngo depth 4\nbench 3\n"
                                     "go infinite\nbench 3\nd\n");
    CAPTURE(text);
    std::size_t found = 0, at = 0;
    for (; (at = text.find(line, at)) != std::string::npos; ++at) ++found;
    CHECK(found == 3);
    CHECK(text.rfind("bestmove ") < text.rfind(line));
    // The position stays as it was.
    CHECK(text.find("FEN: rnbqkbnr/pp1ppppp/8/2p5/4P3/8/PPPP1PPP/RNBQKBNR w KQkq") != std::string::npos);
}

TEST_CASE("bench takes a depth from 1 to 127") {
    const std::string usage = "info string usage: bench [depth], with a depth from 1 to 127\n";
    // If the upper limit broke, this would never end: unlike perft, bench has no position that is quick at any depth.
    for (const char* depth : {"0", "-1", "128", "x", "1x", "4294967297", "99999999999999999999"}) {
        CAPTURE(depth);
        CHECK(replies(std::string("bench ") + depth) == usage);
    }
    std::ostringstream os;
    Output out(os);
    Table table(1);
    CHECK(Uci(table, out).runOnce("bench 1") == 0);
    CHECK(Uci(table, out).runOnce("bench 0") == 1);
}

TEST_CASE("bench without a depth uses the standard one") {
    std::ostringstream os;
    Output out(os);
    Table table(1);
    const std::uint64_t total = bench(BenchDepth, table, out);
    CHECK(replies("bench").starts_with("Bench: " + std::to_string(total) + '\n'));
}

TEST_SUITE_END();
