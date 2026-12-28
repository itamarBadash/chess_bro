#include "position.h"
#include "uci.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <sstream>
#include <string>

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
    Uci(out).run(in);
    return os.str();
}

TEST_CASE("uci and isready replies") {
    CHECK(replies("isready\n") == "readyok\n");

    const std::string text = replies("uci\n");
    CAPTURE(text);
    const std::string name = "id name chess_bro ", rest = "\nid author itaba\nuciok\n";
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
    CHECK(text.ends_with("\nEvaluation: 0\n"));

    std::ostringstream key;
    key << std::hex << Position::start().key();
    CHECK(text.find("Fingerprint: " + key.str() + '\n') != std::string::npos);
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
    for (const char* command : {"setoption", "setoption name", "setoption name value 3", "setoption Nonsense value 3"}) {
        CAPTURE(command);
        CHECK(replies(command) == "info string usage: setoption name N value V\n");
    }
}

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

TEST_CASE("runOnce runs one command and returns the exit code") {
    std::ostringstream os;
    Output out(os);
    Uci uci(out);
    CHECK(uci.runOnce("perft 1 4k3/8/8/8/8/8/4P3/4K3 w - - 0 1") == 0);
    CHECK(os.str().find("\nTotal: 6\n") != std::string::npos);
    for (const char* good : {"uci", "isready", "ucinewgame", "position startpos moves e2e4", "d", "quit", ""}) {
        CAPTURE(good);
        CHECK(uci.runOnce(good) == 0);
    }
    for (const char* bad : {"fly", "perft", "perft 13", "perft 1 x", "position fen x", "position startpos moves e2e5",
                            "position", "setoption", "setoption name Nonsense value 3"}) {
        CAPTURE(bad);
        CHECK(uci.runOnce(bad) == 1);
    }
}

TEST_SUITE_END();
