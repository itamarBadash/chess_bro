#include "datagen.h"
#include "movegen.h"

#include <doctest/doctest.h>

#include <unistd.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

using namespace cb;

TEST_SUITE_BEGIN("datagen");

static std::vector<int> operator+(std::vector<int> a, const std::vector<int>& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

static std::vector<int> times(int count, int score) { return std::vector<int>(std::size_t(count), score); }

TEST_CASE("a mate score wins at once") {
    CHECK(resultByScores({MateBound}, 8) == Result::WhiteWins);
    CHECK(resultByScores({-MateBound}, 8) == Result::BlackWins);
    CHECK(resultByScores({0, 30, Mate - 1}, 8) == Result::WhiteWins);
    CHECK(resultByScores({0, 30, -Mate + 2}, 8) == Result::BlackWins);
    CHECK(!resultByScores({MateBound - 1}, 8));
    CHECK(!resultByScores({-MateBound + 1}, 8));
}

TEST_CASE("a score beyond 900 for the same side wins after 4 half-moves in a row") {
    CHECK(resultByScores(times(4, 901), 8) == Result::WhiteWins);
    CHECK(resultByScores(times(4, -901), 8) == Result::BlackWins);
    CHECK(resultByScores({0, 1600, 1000, 1800, 901}, 9) == Result::WhiteWins);
    // King and queen against king, when the search does not find the mate.
    CHECK(resultByScores({950, 980, 965, 1000}, 120) == Result::WhiteWins);
    CHECK(resultByScores({-950, -980, -965, -1000}, 120) == Result::BlackWins);
    CHECK(!resultByScores(times(3, 901), 8));
    CHECK(!resultByScores(times(3, -901), 8));
    CHECK(!resultByScores({2000, 2000, 2000, 900}, 8));
    CHECK(!resultByScores({-2000, -2000, -2000, -900}, 8));
    CHECK(!resultByScores({900, 2000, 2000, 2000}, 8));
    CHECK(!resultByScores({2000, 2000, 2000, 2000, 0}, 8));
    CHECK(!resultByScores({2000, 2000, 0, 2000, 2000}, 8));
    CHECK(!resultByScores({2000, 2000, -2000, -2000}, 8));
    CHECK(!resultByScores({2000, -2000, 2000, -2000}, 8));
}

TEST_CASE("a score within 10 is a draw after 10 half-moves in a row, from half-move 80") {
    // The second number is the half-move of the first score.
    CHECK(resultByScores(times(10, 10), 80) == Result::Draw);
    CHECK(resultByScores(times(10, -10), 80) == Result::Draw);
    CHECK(resultByScores({10, -10, 0, 5, -5, 1, -1, 9, -9, 0}, 200) == Result::Draw);
    CHECK(!resultByScores(times(9, 0), 80));
    CHECK(!resultByScores({11, 0, 0, 0, 0, 0, 0, 0, 0, 0}, 80));
    CHECK(!resultByScores({0, 0, 0, 0, 0, 0, 0, 0, 0, -11}, 80));
    CHECK(!resultByScores({0, 0, 0, 0, 0, 11, 0, 0, 0, 0, 0}, 80));
    // Earlier scores do not count.
    CHECK(!resultByScores(times(10, 0), 8));
    CHECK(!resultByScores(times(10, 0), 79));
    CHECK(resultByScores(times(11, 0), 79) == Result::Draw);
    CHECK(!resultByScores(times(81, 0), 8));
    CHECK(resultByScores(times(82, 0), 8) == Result::Draw);
}

TEST_CASE("400 half-moves are a draw") {
    // The score at half-move 399 is the last one: after that move the game has 400.
    CHECK(!resultByScores(times(391, 100), 8));
    CHECK(resultByScores(times(392, 100), 8) == Result::Draw);
    CHECK(!resultByScores(times(390, 100), 9));
    CHECK(resultByScores(times(391, 100), 9) == Result::Draw);
    CHECK(resultByScores(times(391, 100) + times(1, Mate - 3), 8) == Result::WhiteWins);
    CHECK(resultByScores(times(388, 100) + times(4, -1600), 8) == Result::BlackWins);
}

static std::optional<Result> byRules(const std::string& fen, std::vector<std::uint64_t> earlierKeys = {}) {
    std::string error;
    return resultByRules(Position::fromFen(fen, error).value(), earlierKeys);
}

TEST_CASE("checkmate and stalemate") {
    CHECK(byRules("7k/6Q1/6K1/8/8/8/8/8 b - - 0 1") == Result::WhiteWins);
    CHECK(byRules("7K/6q1/6k1/8/8/8/8/8 w - - 0 1") == Result::BlackWins);
    CHECK(byRules("7k/5Q2/8/6K1/8/8/8/8 b - - 0 1") == Result::Draw);
    CHECK(byRules("7K/5q2/8/6k1/8/8/8/8 w - - 0 1") == Result::Draw);
    CHECK(!byRules("7k/5Q2/8/6K1/8/8/8/8 w - - 0 1"));
}

TEST_CASE("50 moves, but checkmate goes first") {
    CHECK(!byRules("7k/8/8/8/8/8/R7/1R4K1 w - - 99 90"));
    CHECK(byRules("7k/8/8/8/8/8/R7/1R4K1 w - - 100 90") == Result::Draw);
    CHECK(byRules("7k/6Q1/6K1/8/8/8/8/8 b - - 100 90") == Result::WhiteWins);
}

TEST_CASE("too little material") {
    CHECK(byRules("7k/8/8/8/8/8/8/1N4K1 w - - 0 1") == Result::Draw);
    CHECK(!byRules("7k/8/8/8/8/8/P7/6K1 w - - 0 1"));
}

TEST_CASE("the third time of a position is a draw") {
    const std::string fen = "7k/8/8/8/8/8/R7/1R4K1 w - - 8 20";
    std::string error;
    const std::uint64_t here = Position::fromFen(fen, error).value().key();
    CHECK(!byRules(fen, {1, here, 2, 3, 4}));
    CHECK(byRules(fen, {here, 1, 2, 3, here, 4, 5, 6}) == Result::Draw);
}

struct Run {
    std::string data, printed;
    std::vector<std::string> games;  // the parts of `data`, each one written at once
};

static Run generateData(const DatagenSettings& settings) {
    struct Buffer : std::stringbuf {
        std::vector<std::string> parts;
        std::size_t written = 0;
        int sync() override {
            parts.push_back(str().substr(written));
            written = str().size();
            return 0;
        }
    } buffer;
    std::ostream data(&buffer);
    std::ostringstream os;
    Output out(os);
    Table table(1);
    CHECK(datagen(data, settings, table, out));
    return {buffer.str(), os.str(), buffer.parts};
}

constexpr DatagenSettings SampleSettings{1, 3000, 100};
static const Run& sample() {
    static const Run run = generateData(SampleSettings);
    return run;
}

struct Line {
    Position pos;
    int halfmove;  // from the start of the game
    int score;
    std::string result;
};

static std::vector<std::string> split(const std::string& text, const std::string& separator) {
    std::vector<std::string> parts;
    std::size_t begin = 0;
    for (std::size_t end; (end = text.find(separator, begin)) != std::string::npos; begin = end + separator.size())
        parts.push_back(text.substr(begin, end - begin));
    parts.push_back(text.substr(begin));
    return parts;
}

// Checks the form of every line, and returns the lines of each game. Leaves out games without any.
static std::vector<std::vector<Line>> gamesIn(const Run& run) {
    std::vector<std::vector<Line>> games;
    for (const std::string& part : run.games) {
        if (part.empty()) continue;
        games.emplace_back();
        std::vector<std::string> lines = split(part, "\n");
        REQUIRE(lines.back() == "");
        lines.pop_back();
        for (const std::string& text : lines) {
            CAPTURE(text);
            const std::vector<std::string> fields = split(text, " | ");
            REQUIRE(fields.size() == 3);
            std::string error;
            const auto pos = Position::fromFen(fields[0], error);
            REQUIRE(pos);
            REQUIRE(pos->toFen() == fields[0]);
            const int score = std::stoi(fields[1]);
            REQUIRE(std::to_string(score) == fields[1]);
            const bool knownResult = fields[2] == "1.0" || fields[2] == "0.5" || fields[2] == "0.0";
            REQUIRE(knownResult);

            const int moveNumber = std::stoi(fields[0].substr(fields[0].rfind(' ')));
            const int halfmove = 2 * (moveNumber - 1) + (pos->sideToMove() == Black);
            if (!games.back().empty()) REQUIRE(halfmove > games.back().back().halfmove);
            games.back().push_back({*pos, halfmove, score, fields[2]});
            REQUIRE(games.back()[0].result == fields[2]);
        }
    }
    REQUIRE(!games.empty());
    return games;
}

TEST_CASE("scores and results are from White's side, whoever is to move") {
    // By the side that is ahead, and the side to move. A few may differ with some nets, but not most of them.
    int won[2] = {}, lost[2] = {}, clear[2][2] = {}, wrong[2][2] = {};
    for (const auto& game : gamesIn(sample())) {
        for (const Line& line : game) {
            int material = 0;
            for (Square s = 0; s < 64; ++s) {
                const Piece p = line.pos.pieceOn(s);
                if (p != NoPiece) material += std::array{1, 3, 3, 5, 9, 0}[typeOf(p)] * (colorOf(p) == White ? 1 : -1);
            }
            if (std::abs(material) < 5 || std::abs(line.score) < 300) continue;
            ++((line.score > 0) == (material > 0) ? clear : wrong)[material < 0][line.pos.sideToMove()];
        }
        if (const int last = game.back().score; std::abs(last) > 900)
            ++(game.back().result == (last > 0 ? "1.0" : "0.0") ? won : lost)[last < 0];
    }
    for (const Color ahead : {White, Black}) {
        CHECK(won[ahead] > 4 * lost[ahead]);
        for (const Color toMove : {White, Black}) CHECK(clear[ahead][toMove] > 4 * wrong[ahead][toMove]);
    }
}

TEST_CASE("no position is in check, has a noisy best move or a mate score") {
    int moves = 0;
    for (const auto& game : gamesIn(sample()))
        for (std::size_t i = 0; i < game.size(); ++i) {
            const Line& line = game[i];
            CAPTURE(line.pos.toFen());
            CHECK(!line.pos.inCheck());
            CHECK(std::abs(line.score) < MateBound);
            if (i + 1 == game.size() || game[i + 1].halfmove != line.halfmove + 1) continue;
            // The next position is written too, so it shows which move was the best.
            MoveList legal;
            generateLegal(line.pos, legal);
            int found = 0;
            for (int m = 0; m < legal.size; ++m) {
                Position next = line.pos;
                next.play(legal.moves[m]);
                if (next.toFen() != game[i + 1].pos.toFen()) continue;
                ++found;
                CHECK(!isNoisy(line.pos, legal.moves[m]));
            }
            CHECK(found == 1);
            ++moves;
        }
    CHECK(moves > 300);
}

// The position after the random moves of a game.
static Position opening(SplitMix64& random) {
    Position pos = Position::start();
    for (std::uint64_t left = 8 + random.next() % 2; left > 0; --left) {
        MoveList legal;
        generateLegal(pos, legal);
        pos.play(legal.moves[random.next() % std::uint64_t(legal.size)]);
    }
    return pos;
}

TEST_CASE("a game starts with 8 or 9 random moves, and is dropped if the first score is beyond 400. A position whose "
          "search did not finish depth 1 is not written") {
    Limits limits;
    limits.nodes = 50;
    const std::atomic<bool> stop = false;
    int played[2] = {}, dropped = 0, unfinished = 0;
    for (std::uint64_t seed = 1; seed <= 60; ++seed) {
        CAPTURE(seed);
        SplitMix64 random{seed};
        const Position pos = opening(random);
        Table table(1);
        const SearchResult found =
            std::make_unique<Searcher>(table)->run(pos, {}, limits, stop, [](const SearchInfo&) {});
        const Run run = generateData({seed, 1, limits.nodes});
        if (std::abs(found.score) > 400) {
            CHECK(run.data == generateData({random.state, 1, limits.nodes}).data);  // as if this game had never been
            ++dropped;
        } else if (!pos.inCheck() && !isNoisy(pos, found.best)) {  // otherwise the first position is not written
            const Line first = gamesIn(run)[0][0];
            if (found.depth == 0) {
                CHECK(first.pos.toFen() != pos.toFen());
                ++unfinished;
                continue;
            }
            CHECK(first.pos.toFen() == pos.toFen());
            CHECK(first.score == (pos.sideToMove() == White ? found.score : -found.score));
            ++played[pos.sideToMove()];
        }
    }
    CHECK(played[White] > 0);
    CHECK(played[Black] > 0);
    CHECK(dropped > 0);
    CHECK(unfinished > 0);
}

TEST_CASE("it stops after the game that reaches the number of positions, and prints the totals") {
    const auto games = gamesIn(sample());
    std::size_t positions = 0;
    for (const auto& game : games) {
        CHECK(positions < SampleSettings.positions);
        positions += game.size();
    }
    CHECK(positions >= SampleSettings.positions);
    CHECK(sample().printed.starts_with("Finished: " + std::to_string(sample().games.size()) + " games, " +
                                       std::to_string(positions) + " positions. White won "));

    // A game without any line does not show its result, so this looks at runs of one game, which has a line.
    int white = 0, black = 0;
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        CAPTURE(seed);
        const Run run = generateData({seed, 1, 100});
        if (run.games.size() > 1) continue;
        const std::string result = gamesIn(run)[0][0].result;
        CHECK(run.printed.ends_with(result == "1.0"   ? ". White won 1, drew 0, lost 0\n"
                                    : result == "0.5" ? ". White won 0, drew 1, lost 0\n"
                                                      : ". White won 0, drew 0, lost 1\n"));
        white += result == "1.0";
        black += result == "0.0";
    }
    CHECK(white > 0);
    CHECK(black > 0);

    // One that is reached exactly needs no further game.
    const DatagenSettings exact{1, games[0].size(), 100}, oneMore{1, games[0].size() + 1, 100};
    CHECK(gamesIn(generateData(exact)).size() == 1);
    CHECK(gamesIn(generateData(oneMore)).size() == 2);
}

TEST_CASE("the same seed gives the same data, and another seed or number of nodes does not") {
    const std::string first = generateData({5, 100, 100}).data;
    CHECK(generateData({5, 100, 100}).data == first);
    CHECK(generateData({6, 100, 100}).data != first);
    CHECK(generateData({5, 100, 200}).data != first);

    // Whatever the table held before: here, the same games.
    std::ostringstream data, os;
    Output out(os);
    Table table(1);
    datagen(data, {5, 100, 100}, table, out);
    data.str("");
    datagen(data, {5, 100, 100}, table, out);
    CHECK(data.str() == first);
}

TEST_CASE("a game does not depend on the games before it") {
    // Not every second game changes if the first one leaves its move-ordering memory behind, so this looks at many.
    int pairs = 0;
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        CAPTURE(seed);
        const Run run = generateData({seed, 1, 200});
        const std::string& first = run.data;
        SplitMix64 random{seed};
        opening(random);  // so the second game starts from here
        const std::string second = generateData({random.state, 1, 200}).data;
        if (first == second) continue;  // the game from `seed` was dropped, or has no line
        CHECK(generateData({seed, gamesIn(run)[0].size() + 1, 200}).data == first + second);
        ++pairs;
    }
    CHECK(pairs >= 5);
}

TEST_CASE("each game is written as soon as it is finished") {
    const Run run = generateData({1, 200, 100});
    CHECK(gamesIn(run).size() > 1);  // this also checks that no two games were written together
    CHECK(run.printed.starts_with("Finished: " + std::to_string(run.games.size()) + " games"));
}

// A folder of our own, as other runs of the tests may be busy at the same time.
struct Folder {
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / ("chess_bro_datagen_" + std::to_string(getpid()));
    Folder() { std::filesystem::create_directory(path); }
    ~Folder() { std::filesystem::remove_all(path); }
};

static std::string contents(const std::string& file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

TEST_CASE("the command writes a new file") {
    const Folder folder;
    const std::string file = folder.path / "a.txt";
    std::ostringstream os;
    Output out(os);
    Table table(1);
    CHECK(Uci(table, out).runOnce("datagen out " + file + " seed 5 positions 100 nodes 100") == 0);
    const Run expected = generateData({5, 100, 100});
    CHECK(contents(file) == expected.data);
    CHECK(os.str() == expected.printed);
}

TEST_CASE("without nodes, each search gets 5000") {
    const Folder folder;
    const std::string file = folder.path / "a.txt";
    std::ostringstream os;
    Output out(os);
    Table table(1);
    CHECK(Uci(table, out).runOnce("datagen out " + file + " seed 28 positions 1") == 0);  // a short game
    CHECK(contents(file) == generateData({28, 1, 5000}).data);
}

TEST_CASE("an existing file stays as it is, and a file that cannot be made is an error") {
    const Folder folder;
    const std::string file = folder.path / "a.txt", missing = folder.path / "none" / "a.txt";
    std::ofstream(file) << "precious";
    std::ostringstream os;
    Output out(os);
    Table table(1);
    Uci uci(table, out);
    CHECK(uci.runOnce("datagen out " + file + " seed 5 positions 1 nodes 100") == 1);
    CHECK(contents(file) == "precious");
    CHECK(uci.runOnce("datagen out " + missing + " seed 5 positions 1 nodes 100") == 1);
    CHECK(os.str() == "info string cannot create " + file + ": File exists\n" +
                          "info string cannot create " + missing + ": No such file or directory\n");
}

TEST_CASE("a full disk ends it with an error") {
    std::ofstream full("/dev/full");
    REQUIRE(full);
    std::ostringstream os;
    Output out(os);
    Table table(1);
    CHECK(!datagen(full, {5, 1000000, 100}, table, out));
    CHECK(os.str() == "info string cannot write the data. The disk may be full\n");
}

TEST_SUITE_END();
