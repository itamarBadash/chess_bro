#include "nnue.h"
#include "position.h"
#include "uci.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <iterator>
#include <limits>
#include <mutex>
#include <sstream>
#include <streambuf>
#include <string>
#include <thread>
#include <vector>

using namespace cb;

TEST_SUITE_BEGIN("uci");

TEST_CASE("Output writes a whole line and flushes it") {
    struct Buffer : std::stringbuf {
        std::string flushed;
        int sync() override {
            flushed = str();
            return 0;
        }
    } buffer;
    std::ostream stream(&buffer);
    Output out(stream);
    out.line("readyok");
    CHECK(buffer.flushed == "readyok\n");
    out.line("");
    CHECK(buffer.flushed == "readyok\n\n");
}

// Everything the engine prints for this input.
static std::string replies(const std::string& input) {
    std::istringstream in(input);
    std::ostringstream os;
    Output out(os);
    Table table(1);
    Uci(table, out).run(in);
    return os.str();
}

TEST_CASE("uci and isready replies") {
    CHECK(replies("isready\n") == "readyok\n");

    const std::string text = replies("uci\n");
    CAPTURE(text);
    const std::string name = "id name chess_bro ", rest = "\nid author itaba\n"
                                                          "option name Hash type spin default 16 min 1 max 32768\n"
                                                          "uciok\n";
    REQUIRE(text.starts_with(name));
    REQUIRE(text.ends_with(rest));
    const std::string version = text.substr(name.size(), text.size() - name.size() - rest.size());
    if (version != "unknown") {  // built from something other than a Git checkout
        CHECK(version.size() >= 4);
        CHECK(version.find_first_not_of("0123456789abcdef") == std::string::npos);
    }
}

TEST_CASE("lines: spaces, carriage returns, empty lines, unknown commands, quit and end of input") {
    CHECK(replies("  isready  \n") == "readyok\n");
    CHECK(replies("isready\r\n") == "readyok\n");
    CHECK(replies("isready now\n") == "readyok\n");  // further words do not matter
    CHECK(replies("") == "");
    CHECK(replies("\n   \n\r\n") == "");
    CHECK(replies("isready") == "readyok\n");  // no line end
    CHECK(replies("fly me\nisready\n") == "info string unknown command: fly\nreadyok\n");
    CHECK(replies("ISREADY\n") == "info string unknown command: ISREADY\n");
    CHECK(replies("isready\nquit\nisready\n") == "readyok\n");
    CHECK(replies(" quit \r\nisready\n") == "");
}

static int evaluate(const Position& pos) {
    const auto acc = std::make_unique<Accumulator>();
    refresh(netData, pos, *acc);
    return evaluate(netData, *acc, pos.sideToMove());
}

TEST_CASE("d shows the board, FEN, fingerprint and evaluation") {
    const std::string text = replies("d\n");
    CAPTURE(text);
    CHECK(text.starts_with("r n b q k b n r\n"
                           "p p p p p p p p\n"
                           ". . . . . . . .\n"
                           ". . . . . . . .\n"
                           ". . . . . . . .\n"
                           ". . . . . . . .\n"
                           "P P P P P P P P\n"
                           "R N B Q K B N R\n"
                           "FEN: rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1\n"
                           "Fingerprint: "));
    CHECK(text.ends_with("\nEvaluation: " + std::to_string(evaluate(Position::start())) + '\n'));

    std::ostringstream key;
    key << std::hex << Position::start().key();
    CHECK(text.find("Fingerprint: " + key.str() + '\n') != std::string::npos);

    std::string error;
    const std::string queen = "4k3/8/8/8/8/8/8/3QK3 b - - 0 1";  // Black is to move, and behind
    const int score = evaluate(Position::fromFen(queen, error).value());
    REQUIRE(score < 0);
    CHECK(replies("position fen " + queen + "\nd\n").ends_with("\nEvaluation: " + std::to_string(score) + '\n'));
}

// The FEN that `d` shows after these commands, with the first line of any complaint before it.
static std::string positionAfter(const std::string& commands) {
    const std::string text = replies(commands + "\nd\n");
    const std::string complaint = text.starts_with("info") ? text.substr(0, text.find('\n') + 1) : "";
    const std::size_t fen = text.find("\nFEN: ") + 6;
    return complaint + text.substr(fen, text.find('\n', fen) - fen);
}

static const std::string Start = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";
static const std::string Corners = "r3k2r/1P6/8/8/8/8/6p1/R3K2R w KQkq - 5 9";

TEST_CASE("position with a start position or a FEN") {
    CHECK(positionAfter("position startpos") == Start);
    CHECK(positionAfter("position fen " + Corners) == Corners);
    CHECK(positionAfter("position fen 4k3/8/8/8/8/8/8/4K3 b - -") == "4k3/8/8/8/8/8/8/4K3 b - - 0 1");
    CHECK(positionAfter("position fen " + Corners + "\nposition startpos") == Start);
}

TEST_CASE("position with moves, castling and promotion") {
    CHECK(positionAfter("position startpos moves") == Start);
    CHECK(positionAfter("position startpos moves e2e4") ==
          "rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1");
    CHECK(positionAfter("position startpos moves e2e4 a7a6 e4e5 d7d5 e5d6") ==
          "rnbqkbnr/1pp1pppp/p2P4/8/8/8/PPPP1PPP/RNBQKBNR b KQkq - 0 3");

    const std::string castling = "position fen r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 5 9 moves ";
    CHECK(positionAfter(castling + "e1g1 e8c8") == "2kr3r/8/8/8/8/8/8/R4RK1 w - - 7 10");
    CHECK(positionAfter(castling + "e1c1 e8g8") == "r4rk1/8/8/8/8/8/8/2KR3R w - - 7 10");

    const std::string promotion = "position fen r7/1P6/8/4k3/8/4K3/6p1/7R w - - 5 9 moves ";
    CHECK(positionAfter(promotion + "b7a8q g2h1n") == "Q7/8/8/4k3/8/4K3/8/7n w - - 0 10");
    CHECK(positionAfter(promotion + "b7b8r g2g1b") == "rR6/8/8/4k3/8/4K3/8/6bR w - - 0 10");
}

TEST_CASE("a wrong position command leaves the old position in place") {
    const std::string old = "position fen " + Corners + "\n";
    auto keeps = [&](const std::string& command, const std::string& complaint) {
        CAPTURE(command);
        CHECK(positionAfter(old + command) == "info string " + complaint + "\n" + Corners);
    };
    keeps("position fen 4k3/8/8/8/8/8/8/8 w - - 0 1", "bad FEN: each side must have exactly one king");
    keeps("position fen 4k3/8/8/8/8/8/8/8 w - - 0 1 moves e2e4", "bad FEN: each side must have exactly one king");
    keeps("position fen", "bad FEN: FEN must have 4 to 6 fields");
    keeps("position fen moves e2e4", "bad FEN: FEN must have 4 to 6 fields");
    keeps("position startpos moves e2e4 e7e5 e4e5 g8f6", "illegal move: e4e5");
    keeps("position startpos moves e2e5", "illegal move: e2e5");
    keeps("position startpos moves E2E4", "illegal move: E2E4");
    keeps("position startpos moves 0000", "illegal move: 0000");
    keeps("position startpos moves e2e4 moves e7e5", "illegal move: moves");
    keeps("position fen " + Corners + " moves b7b8", "illegal move: b7b8");  // no promotion piece
    keeps("position fen 4k3/8/8/8/8/8/4r3/3RK3 w - - 0 1 moves d1d2", "illegal move: d1d2");  // still in check

    const std::string usage = "usage: position startpos|fen F [moves ...]";
    keeps("position", usage);
    keeps("position moves e2e4", usage);
    keeps("position e2e4", usage);
    keeps("position startpos e2e4", usage);
    keeps("position startpos fen " + Start, usage);
}

TEST_CASE("ucinewgame goes back to the start position") {
    CHECK(positionAfter("position fen " + Corners + "\nucinewgame") == Start);
}

TEST_CASE("setoption with an unknown name") {
    CHECK(replies("setoption name Nonsense value 3\n") == "info string unknown option: Nonsense\n");
    CHECK(replies("setoption name Two Words value 3 4\n") == "info string unknown option: Two Words\n");
    CHECK(replies("setoption name Button\n") == "info string unknown option: Button\n");
    for (const char* command :
         {"setoption", "setoption name", "setoption name value 3", "setoption Nonsense value 3"}) {
        CAPTURE(command);
        CHECK(replies(command) == "info string usage: setoption name N value V\n");
    }
}

TEST_CASE("setoption Hash takes a whole number from 1 to 32768") {
    for (const char* good : {"setoption name Hash value 1", "setoption name hASH value 2"}) {
        CAPTURE(good);
        CHECK(replies(good) == "");
    }
    for (const char* bad : {"", " value", " value 0", " value -1", " value 32769", " value 4294967297",
                            " value 99999999999999999999", " value x", " value 1x", " value 1.5", " value 1 2"}) {
        CAPTURE(bad);
        CHECK(replies(std::string("setoption name Hash") + bad) ==
              "info string Hash must be a whole number from 1 to 32768\n");
    }
}

TEST_CASE("ucinewgame and setoption Hash empty the table, a wrong value does not") {
    std::ostringstream os;
    Output out(os);
    Table table(1);
    Uci uci(table, out);
    for (const std::string command : {"ucinewgame", "setoption name Hash value 2"}) {
        CAPTURE(command);
        CHECK(uci.runOnce("go depth 4 movetime 5000") == 0);
        CHECK(table.hashFull() > 0);
        CHECK(uci.runOnce("setoption name Hash value 0") == 1);
        CHECK(table.hashFull() > 0);
        CHECK(uci.runOnce(command) == 0);
        CHECK(table.hashFull() == 0);
    }
}

TEST_CASE("ucinewgame forgets the history of quiet moves") {
    std::ostringstream os;
    Output out(os);
    Table table(1);
    Uci uci(table, out);
    auto nodes = [&] {
        os.str("");
        CHECK(uci.runOnce("go depth 5") == 0);
        const std::string text = os.str().substr(os.str().find("info depth 5 "));
        return std::stoull(text.substr(text.find(" nodes ") + 7));
    };
    const auto first = nodes();
    table.clear();
    CHECK(nodes() != first);
    CHECK(uci.runOnce("ucinewgame") == 0);
    CHECK(nodes() == first);
}

#if !__has_feature(thread_sanitizer)
extern std::atomic<std::size_t> memoryLimit, memoryUsed;  // see test_table.cpp

TEST_CASE("setoption Hash sets the size, and says so if there is not enough memory") {
    constexpr std::size_t MB = 1024 * 1024;
    std::ostringstream os;
    Output out(os);
    Table table(1);
    Uci uci(table, out);
    CHECK(uci.runOnce("setoption name Hash value 3") == 0);
    CHECK(memoryUsed == 3 * MB);
    CHECK(os.str() == "");
    memoryLimit = 20 * MB;
    CHECK(uci.runOnce("setoption name Hash value 32768") == 1);
    memoryLimit = std::numeric_limits<std::size_t>::max();
    CHECK(memoryUsed == 16 * MB);
    CHECK(os.str() == "info string not enough memory for Hash 32768, using 16 MB\n");
}
#endif

TEST_CASE("perft shows each first move with its count, then total, time and speed") {
    const std::string text = replies("perft 3\n");
    CAPTURE(text);
    CHECK(text.starts_with("a2a3: 380\n"));
    CHECK(text.find("\ne2e4: 600\n") != std::string::npos);
    CHECK(std::count(text.begin(), text.end(), '\n') == 20 + 3);
    const std::size_t total = text.find("\nTotal: 8902\nTime: "), speed = text.find(" ms\nSpeed: ");
    CHECK(total != std::string::npos);
    CHECK(speed > total);
    CHECK(text.ends_with(" positions per second\n"));
}

TEST_CASE("perft: total, time and speed agree with each other") {
    const std::string text = replies("perft 4\n");
    CAPTURE(text);
    std::istringstream in(text.substr(text.find("Total: ")));
    std::string word;
    std::uint64_t total = 0, ms = 0, speed = 0;
    in >> word >> total >> word >> ms >> word >> word >> speed;
    REQUIRE(total == 197281);
    // It took from `ms` up to `ms + 1` milliseconds, however fast the computer is. One more either way for rounding.
    CHECK(speed + 1 >= total * 1000 / (ms + 1));
    if (ms > 0) CHECK(speed <= total * 1000 / ms + 1);
}

TEST_CASE("perft uses the current position, or the FEN after the depth") {
    const std::string pawn = "4k3/8/8/8/8/8/4P3/4K3 w - - 0 1";
    CHECK(replies("position fen " + pawn + "\nperft 1\n").find("\nTotal: 6\n") != std::string::npos);
    CHECK(replies("perft 1 " + pawn + "\n").find("\nTotal: 6\n") != std::string::npos);
    CHECK(positionAfter("perft 1 " + pawn).ends_with(Start));  // which does not become the current position
    CHECK(replies("perft 1 4k3 w\n") == "info string bad FEN: FEN must have 4 to 6 fields\n");
}

TEST_CASE("perft takes a depth from 1 to 12") {
    const std::string mate = " 7k/6Q1/6K1/8/8/8/8/8 b - - 0 1\n";  // no moves, so any depth is quick
    CHECK(replies("perft 1" + mate).starts_with("Total: 0\n"));
    CHECK(replies("perft 12" + mate).starts_with("Total: 0\n"));
    for (const char* depth : {"", "0", "13", "-1", "+1", "x", "1x", "4294967297", "99999999999999999999"}) {
        CAPTURE(depth);
        CHECK(replies("perft " + (depth + mate)) == "info string usage: perft N [fen], with N from 1 to 12\n");
    }
    CHECK(replies("perft\n") == "info string usage: perft N [fen], with N from 1 to 12\n");
}

// Everything these commands print. Each search ends before the next command.
static std::string repliesInTurn(const std::vector<std::string>& commands) {
    std::ostringstream os;
    Output out(os);
    Table table(1);
    Uci uci(table, out);
    // The extra time limit is only reached if the other limits are broken. The test then fails instead of hanging.
    for (const std::string& command : commands)
        CHECK(uci.runOnce(command.starts_with("go ") ? command + " movetime 5000" : command) == 0);
    return os.str();
}

static std::vector<std::string> linesOf(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) lines.push_back(line);
    return lines;
}

TEST_CASE("go depth 3 prints a line for each depth and exactly one bestmove") {
    const std::string text = repliesInTurn({"go depth 3"});
    CAPTURE(text);
    const std::vector<std::string> lines = linesOf(text);
    REQUIRE(lines.size() == 4);
    for (int i = 0; i < 3; ++i) CHECK(lines[std::size_t(i)].starts_with("info depth " + std::to_string(i + 1) + ' '));
    const std::string pv = lines[2].substr(lines[2].find(" pv ") + 4);
    CHECK(lines[3] == "bestmove " + pv.substr(0, 4));
}

static std::string infoWith(int score, std::uint64_t nodes = 5000, std::int64_t timeMs = 20) {
    return infoLine({7, 12, score, nodes, timeMs, 123, {makeMove(12, 28), makeMove(52, 60, Promotion, Queen)}});
}

TEST_CASE("info line") {
    CHECK(infoWith(-35) ==
          "info depth 7 seldepth 12 score cp -35 nodes 5000 nps 250000 hashfull 123 time 20 pv e2e4 e7e8q");
    // Under a millisecond counts as one.
    CHECK(infoWith(0, 3, 0) ==
          "info depth 7 seldepth 12 score cp 0 nodes 3 nps 3000 hashfull 123 time 0 pv e2e4 e7e8q");
    // 500 years at 1000 positions per millisecond
    CHECK(infoWith(0, 16000000000000000, 16000000000000).find(" nps 1000000 hashfull 123 time 16000000000000 ") !=
          std::string::npos);
}

TEST_CASE("mate scores are in full moves, for both signs and for even and odd distances") {
    struct Case {
        int score;
        std::string text;
    };
    for (const auto& [score, text] : {
             Case{Mate - 1, "mate 1"}, Case{Mate - 2, "mate 1"}, Case{Mate - 3, "mate 2"}, Case{Mate - 4, "mate 2"},
             Case{-(Mate - 1), "mate 0"}, Case{-(Mate - 2), "mate -1"}, Case{-(Mate - 3), "mate -1"},
             Case{-(Mate - 4), "mate -2"}, Case{-(Mate - 5), "mate -2"},
             // The furthest mates, and the largest scores that are not mates
             Case{MateBound, "mate 64"}, Case{-MateBound, "mate -64"},
             Case{MateBound - 1, "cp 30871"}, Case{-(MateBound - 1), "cp -30871"},
         }) {
        CAPTURE(score);
        CHECK(infoWith(score).find(" score " + text + " nodes ") != std::string::npos);
    }
    // Both sides have only one legal move until the mate, so any net finds it at once.
    const std::string winning = repliesInTurn({"position fen 7k/1R6/8/R7/8/7p/6pP/7K w - - 0 1", "go depth 3"});
    CHECK(winning.find(" score mate 2 nodes ") != std::string::npos);
    const std::string losing = repliesInTurn({"position fen 7k/1R6/8/8/8/8/R7/6K1 b - - 0 1", "go depth 3"});
    CHECK(losing.find(" score mate -1 nodes ") != std::string::npos);
}

// The limits in a `go` command, after checking what was wrong with it.
static Limits limitsOf(const std::string& command, const std::vector<std::string>& expectedProblems = {}) {
    CAPTURE(command);
    std::vector<std::string> words, problems;
    std::istringstream in(command);
    for (std::string word; in >> word;) words.push_back(word);
    const Limits limits = parseLimits(words, problems);
    CHECK(problems == expectedProblems);
    return limits;
}

TEST_CASE("each go limit reaches Limits") {
    const Limits none = limitsOf("go infinite");
    CHECK(none.infinite);
    CHECK(!none.timeMs[White]);
    CHECK(!none.timeMs[Black]);
    CHECK(none.incMs[White] == 0);
    CHECK(none.incMs[Black] == 0);
    CHECK(none.movesToGo == 0);
    CHECK(!none.moveTimeMs);
    CHECK(none.depth == 0);
    CHECK(none.nodes == 0);

    const Limits all = limitsOf("go wtime 1 btime 2 winc 3 binc 4 movestogo 5 movetime 6 depth 7 nodes 8");
    CHECK(all.timeMs[White] == 1);
    CHECK(all.timeMs[Black] == 2);
    CHECK(all.incMs[White] == 3);
    CHECK(all.incMs[Black] == 4);
    CHECK(all.movesToGo == 5);
    CHECK(all.moveTimeMs == 6);
    CHECK(all.depth == 7);
    CHECK(all.nodes == 8);
    CHECK(!all.infinite);

    CHECK(limitsOf("go").infinite);  // no limits at all
    CHECK(limitsOf("go infinite depth 3").infinite);
    CHECK(limitsOf("go infinite depth 3").depth == 3);
    for (const std::string name : {"wtime", "btime", "winc", "binc", "movestogo", "movetime", "depth", "nodes"})
        CHECK(!limitsOf("go " + name + " 9").infinite);

    const auto before = std::chrono::steady_clock::now();
    const auto start = limitsOf("go").start;
    CHECK(before <= start);
    CHECK(start <= std::chrono::steady_clock::now());
}

TEST_CASE("go: unknown words are skipped, and a bad number leaves that limit out") {
    CHECK(limitsOf("go ponder searchmoves e2e4 7 depth 3 mate 2").depth == 3);
    for (const std::string name : {"wtime", "btime", "winc", "binc", "movestogo", "movetime", "depth", "nodes"})
        for (const char* bad : {"", "x", "1x", "1.5", "+1", "-", "0x10", "99999999999999999999x"})
            CHECK(limitsOf("go " + name + ' ' + bad, {"bad number after " + name}).infinite);
    for (const std::string name : {"movestogo", "depth", "nodes"})
        for (const char* bad : {"-1", "-2147483648", "-9223372036854775808", "-99999999999999999999"})
            CHECK(limitsOf("go " + name + ' ' + bad, {"bad number after " + name}).infinite);
    // 0 would mean "no limit" to the search.
    CHECK(limitsOf("go depth 0", {"bad number after depth"}).infinite);
    CHECK(limitsOf("go nodes 0", {"bad number after nodes"}).infinite);
    CHECK(limitsOf("go movestogo 0").movesToGo == 0);  // "not known"

    const Limits others = limitsOf("go wtime btime 5 depth x nodes -3 movetime 6",
                                   {"bad number after wtime", "bad number after depth", "bad number after nodes"});
    CHECK(!others.timeMs[White]);
    CHECK(others.timeMs[Black] == 5);
    CHECK(others.depth == 0);
    CHECK(others.nodes == 0);
    CHECK(others.moveTimeMs == 6);
    CHECK(!others.infinite);
}

TEST_CASE("go: every time is held between -1,000,000,000 and 1,000,000,000 ms") {
    struct Case {
        const char* text;
        std::int64_t held;
    };
    constexpr std::int64_t Most = 1000000000;
    for (const auto& [text, held] : {
             Case{"999999999", Most - 1}, Case{"1000000000", Most}, Case{"1000000001", Most},
             Case{"9223372036854775806", Most}, Case{"9223372036854775807", Most},  // the 64-bit maximum
             Case{"9223372036854775808", Most}, Case{"18446744073709551617", Most},  // too long for 64 bits
             Case{"100000000000000000000000000000000000000000", Most},
             Case{"0", 0}, Case{"-1", -1}, Case{"-999999999", 1 - Most}, Case{"-1000000000", -Most},
             Case{"-1000000001", -Most}, Case{"-9223372036854775808", -Most}, Case{"-9223372036854775809", -Most},
             Case{"-18446744073709551617", -Most}, Case{"-100000000000000000000000000000000000000000", -Most},
         }) {
        const std::string number = std::string(" ") + text;
        const Limits limits = limitsOf("go wtime" + number + " btime" + number + " winc" + number + " binc" + number +
                                       " movetime" + number);
        CAPTURE(text);
        CHECK(limits.timeMs[White] == held);
        CHECK(limits.timeMs[Black] == held);
        CHECK(limits.incMs[White] == held);
        CHECK(limits.incMs[Black] == held);
        CHECK(limits.moveTimeMs == held);
    }
}

TEST_CASE("go: large counts are held too") {
    CHECK(limitsOf("go depth 126").depth == 126);
    for (const char* depth : {"127", "128", "2147483648", "4294967297", "9223372036854775808"})
        CHECK(limitsOf(std::string("go depth ") + depth).depth == MaxPly - 1);

    CHECK(limitsOf("go movestogo 2147483647").movesToGo == 2147483647);
    for (const char* moves : {"2147483648", "4294967297", "99999999999999999999"})
        CHECK(limitsOf(std::string("go movestogo ") + moves).movesToGo == 2147483647);

    CHECK(limitsOf("go nodes 4294967297").nodes == 4294967297);
    CHECK(limitsOf("go nodes 9223372036854775807").nodes == 9223372036854775807);
    CHECK(limitsOf("go nodes 99999999999999999999").nodes == 9223372036854775807);
}

TEST_CASE("go searches the current position, and knows the earlier ones of the game") {
    // White is a queen down. After these moves, g1h1 repeats a position for the third time.
    const std::string game = "position fen k7/8/8/8/8/2q5/8/7K w - - 0 1 moves"
                             " h1g1 a8b8 g1h1 b8a8 h1g1 a8b8 g1h1 b8a8 h1g1 a8b8";
    const std::string sameBoard = "position fen 1k6/8/8/8/8/2q5/8/6K1 w - - 10 6";
    auto isDraw = [](const std::vector<std::string>& commands) {
        const std::string text = repliesInTurn(commands);
        CAPTURE(text);
        CHECK(text.find("\nbestmove ") != std::string::npos);
        return text.find(" score cp 0 ") != std::string::npos;
    };
    CHECK(isDraw({game, "go depth 1"}));
    CHECK(!isDraw({sameBoard, "go depth 1"}));
    CHECK(!isDraw({game, sameBoard, "go depth 1"}));  // a new position brings its own past
    CHECK(!isDraw({game, "ucinewgame", sameBoard, "go depth 1"}));
    CHECK(isDraw({game, "go depth 1", "go depth 1"}));

    // Rejected commands change nothing.
    std::ostringstream os;
    Output out(os);
    Table table(1);
    Uci uci(table, out);
    CHECK(uci.runOnce(game) == 0);
    CHECK(uci.runOnce("position startpos moves e2e4 e2e5") == 1);
    CHECK(uci.runOnce("position fen 8/8 moves e2e4") == 1);
    CHECK(uci.runOnce("go depth 1 movetime 5000") == 0);
    CHECK(os.str().find(" score cp 0 ") != std::string::npos);
}

TEST_CASE("go without a legal move answers 0000") {
    CHECK(repliesInTurn({"position fen 7k/6Q1/6K1/8/8/8/8/8 b - - 0 1", "go depth 3"}) == "bestmove 0000\n");
}

TEST_CASE("10,000 lines of random words never crash it, and every go gets one answer") {
    // The depth of perft is fixed, so that a broken depth limit cannot make this test hang.
    constexpr const char* Commands[] = {"uci",       "isready", "ucinewgame", "position startpos", "position fen",
                                        "setoption", "perft 2", "d",          "go",                "stop"};
    constexpr const char* Words[] = {
        "position", "startpos", "fen", "moves", "e2e4", "e7e5", "g1f3", "e1g1", "b7b8q", "0000", "name", "value",
        "Hash",
        "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", "4k3/8/8/8/8/8/8/4K3 w - - 0 1",
        "7k/6Q1/6K1/8/8/8/8/8 b - - 0 1", "4k3/8/8/8/8/8/8/4K3", "w", "b", "-", "KQkq", "go", "perft", "quit",
        "infinite",
        "wtime", "btime", "winc", "binc", "movestogo", "movetime", "depth", "nodes", "0", "1", "2", "-1", "1x",
        "1000000001", "9223372036854775807", "99999999999999999999", "-99999999999999999999", "\t", "\xff", "\r", ""};
    SplitMix64 random{1};
    std::string input;
    int gos = 0, readies = 0;
    for (int i = 0; i < 10000; ++i) {
        const std::string command = Commands[random.next() % std::size(Commands)];
        gos += command == "go";
        readies += command == "isready";
        input += command;
        for (std::uint64_t words = random.next() % 8; words > 0; --words)
            input += std::string(" ") + Words[random.next() % std::size(Words)];
        input += '\n';
    }
    int answers = 0, readyoks = 0;
    for (const std::string& line : linesOf(replies(input))) {
        answers += line.starts_with("bestmove ");
        readyoks += line == "readyok";
    }
    CHECK(answers == gos);
    CHECK(readyoks == readies);
}

TEST_CASE("go says which numbers were bad, and searches with the other limits") {
    const std::string text = repliesInTurn({"go wtime x depth 1 nodes -5"});
    CAPTURE(text);
    CHECK(text.starts_with("info string bad number after wtime\ninfo string bad number after nodes\ninfo depth 1 "));
    CHECK(text.find("\nbestmove ") != std::string::npos);
}

TEST_CASE("the time that go waits for an earlier search counts") {
    // Printing the first bestmove takes 100 ms, and the second go has to wait for that.
    struct SlowBuffer : std::stringbuf {
        std::streamsize xsputn(const char* s, std::streamsize n) override {
            if (std::string_view(s, std::size_t(n)).starts_with("bestmove") && !slept) {
                slept = true;
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            return std::stringbuf::xsputn(s, n);
        }
        bool slept = false;
    } buffer;
    std::ostream stream(&buffer);
    Output out(stream);
    std::istringstream in("go infinite\ngo depth 1\n");
    Table table(1);
    Uci(table, out).run(in);

    const std::string text = buffer.str(), second = text.substr(text.find("bestmove "));
    CAPTURE(text);
    const std::size_t time = second.find(" time ");
    REQUIRE(time != std::string::npos);
    CHECK(std::stoll(second.substr(time + 6)) >= 100);
}

TEST_CASE("datagen needs all its words, in order, and whole numbers") {
    const std::string usage = "info string usage: datagen out FILE seed N positions N [nodes N], with a seed of 0 or "
                              "more, and at least 1 position and node\n";
    // None of these may run: the folder does not exist, so that would give another message.
    const std::string start = "datagen out /nonexistent/file ";
    for (const std::string& command :
         {std::string("datagen"), std::string("datagen out"), std::string("datagen out /nonexistent/file"),
          start + "seed 1", start + "seed 1 positions", start + "seed 1 positions 1 nodes",
          start + "seed 1 positions 1 nodes 1 more", start + "seed 1 positions 1 depth 1",
          start + "seeds 1 positions 1", start + "seed 1 games 1",
          std::string("datagen in /nonexistent/file seed 1 positions 1"), start + "seed -1 positions 1",
          start + "seed x positions 1", start + "seed 1x positions 1",
          start + "seed 99999999999999999999 positions 1", start + "seed 1 positions 0", start + "seed 1 positions x",
          start + "seed 1 positions 1 nodes 0", start + "seed 1 positions 1 nodes -5"}) {
        CAPTURE(command);
        CHECK(replies(command) == usage);
    }
    const std::string runs = "info string cannot create /nonexistent/file: No such file or directory\n";
    CHECK(replies(start + "seed 0 positions 1") == runs);
    CHECK(replies(start + "seed 9223372036854775806 positions 1 nodes 1") == runs);
}

TEST_CASE("run ends the search before it returns") {
    std::ostringstream os;
    Output out(os);
    Table table(1);
    Uci uci(table, out);
    for (const char* input : {"go infinite", "go infinite\nquit\n"}) {
        os.str("");
        std::istringstream in(input);
        uci.run(in);
        CHECK(os.str().find("bestmove ") != std::string::npos);
    }
}

TEST_CASE("runOnce runs one command and returns the exit code") {
    std::ostringstream os;
    Output out(os);
    Table table(1);
    Uci uci(table, out);
    CHECK(uci.runOnce("perft 1 4k3/8/8/8/8/8/4P3/4K3 w - - 0 1") == 0);
    CHECK(os.str().find("\nTotal: 6\n") != std::string::npos);
    for (const char* good : {"uci", "isready", "ucinewgame", "position startpos moves e2e4", "d", "quit", ""}) {
        CAPTURE(good);
        CHECK(uci.runOnce(good) == 0);
    }
    for (const char* bad : {"fly", "perft", "perft 13 7k/6Q1/6K1/8/8/8/8/8 b - - 0 1",
                            "perft 1 x", "position fen x", "position startpos moves e2e5",
                            "position", "setoption", "setoption name Nonsense value 3", "datagen"}) {
        CAPTURE(bad);
        CHECK(uci.runOnce(bad) == 1);
    }
}

TEST_SUITE_END();

TEST_SUITE_BEGIN("threads");

// Carries text from one thread to another. Reading waits for the text, but gives up after 30 seconds, so that a broken
// engine fails the test instead of hanging it.
class Pipe : public std::streambuf {
public:
    void close() {
        const std::lock_guard lock(mutex);
        closed = true;
        changed.notify_all();
    }

protected:
    std::streamsize xsputn(const char* s, std::streamsize n) override {
        const std::lock_guard lock(mutex);
        waiting.append(s, std::size_t(n));
        changed.notify_all();
        return n;
    }
    int_type overflow(int_type c) override {
        const char one = traits_type::to_char_type(c);
        xsputn(&one, 1);
        return c;
    }
    int_type underflow() override {
        std::unique_lock lock(mutex);
        changed.wait_for(lock, std::chrono::seconds(30), [&] { return closed || !waiting.empty(); });
        if (waiting.empty()) return traits_type::eof();
        reading.swap(waiting);
        waiting.clear();
        setg(reading.data(), reading.data(), reading.data() + reading.size());
        return traits_type::to_int_type(reading[0]);
    }

private:
    std::mutex mutex;
    std::condition_variable changed;
    std::string waiting, reading;
    bool closed = false;
};

// An engine running on its own thread, as a chess app sees it.
class Session {
public:
    ~Session() {
        toEngine.close();
        engine.join();
    }
    void send(std::string_view line) { commands << line << '\n' << std::flush; }
    void endInput() { toEngine.close(); }
    // The next line that is not an `info` line, or nothing at the end.
    std::string reply() {
        std::string line;
        while (std::getline(replies, line))
            if (!line.starts_with("info ")) return line;
        return "";
    }

private:
    Pipe toEngine, fromEngine;
    std::ostream commands{&toEngine};
    std::istream replies{&fromEngine};
    std::thread engine{[this] {
        std::istream in(&toEngine);
        std::ostream os(&fromEngine);
        Output out(os);
        Table table(1);
        Uci(table, out).run(in);
        fromEngine.close();
    }};
};

constexpr int Repeats = 100;

TEST_CASE("go infinite prints no bestmove until stop, even if the search ends by itself") {
    Session session;
    session.send("position fen 7k/6Q1/6K1/8/8/8/8/8 b - - 0 1");  // no legal move, so the search ends at once
    for (int i = 0; i < Repeats; ++i) {
        session.send(i % 2 ? "go infinite" : "go");
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        session.send("isready");
        REQUIRE(session.reply() == "readyok");
        session.send("stop");
        REQUIRE(session.reply() == "bestmove 0000");
    }
}

TEST_CASE("stop right after go works") {
    Session session;
    for (int i = 0; i < Repeats; ++i) {
        session.send(i % 2 ? "go infinite" : "go depth 127");
        session.send("stop");
        REQUIRE(session.reply().starts_with("bestmove "));
    }
    session.send("stop");  // with nothing to stop
    session.send("isready");
    CHECK(session.reply() == "readyok");  // and no second bestmove for any of them
}

TEST_CASE("go during a search ends that search first") {
    Session session;
    for (int i = 0; i < Repeats; ++i) {
        session.send("position startpos");
        session.send("go infinite");
        session.send("position fen 7k/6Q1/6K1/8/8/8/8/8 b - - 0 1");
        session.send("go depth 1");
        const std::string first = session.reply();
        REQUIRE(first.starts_with("bestmove "));
        REQUIRE(first != "bestmove 0000");
        REQUIRE(session.reply() == "bestmove 0000");
    }
    session.send("isready");
    CHECK(session.reply() == "readyok");
}

TEST_CASE("isready, position and d answer during a search, without ending it") {
    Session session;
    for (int i = 0; i < Repeats; ++i) {
        session.send("position startpos");
        session.send("go infinite");
        session.send("isready");
        REQUIRE(session.reply() == "readyok");
        session.send("position fen 4k3/8/8/8/8/8/8/4K3 w - - 0 1");
        session.send("d");
        REQUIRE(session.reply() == ". . . . k . . .");
        for (int line = 0; line < 10; ++line) REQUIRE(!session.reply().starts_with("bestmove"));
        session.send("stop");
        const std::string answer = session.reply();
        REQUIRE(answer.starts_with("bestmove "));
        REQUIRE(answer.substr(9, 2) != "e1");  // it still searched the start position
    }
}

TEST_CASE("quit, or the end of the input, during a search") {
    for (int i = 0; i < Repeats; ++i) {
        Session session;
        session.send("go infinite");
        if (i % 2) session.send("quit");
        else session.endInput();
        REQUIRE(session.reply().starts_with("bestmove "));
        REQUIRE(session.reply() == "");
    }
}

TEST_CASE("ucinewgame, setoption, perft and datagen end a search first") {
    Session session;
    for (int i = 0; i < Repeats; ++i)
        for (const char* command :
             {"ucinewgame", "setoption name Nonsense value 3", "setoption name Hash value 1", "perft 1",
              "datagen"}) {
            CAPTURE(command);
            session.send("go infinite");
            session.send(command);
            session.send("isready");
            REQUIRE(session.reply().starts_with("bestmove "));
            if (std::string_view(command) == "perft 1") REQUIRE(session.reply() == "a2a3: 1");
            std::string line = session.reply();
            while (line != "readyok") {
                REQUIRE(!line.empty());
                REQUIRE(!line.starts_with("bestmove"));
                line = session.reply();
            }
        }
}

TEST_SUITE_END();
