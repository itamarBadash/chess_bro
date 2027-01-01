#pragma once

#include "position.h"
#include "search.h"

#include <atomic>
#include <istream>
#include <memory>
#include <mutex>
#include <ostream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace cb {

// The output lock. Each line is written whole, even if several threads have something to say.
class Output {
public:
    explicit Output(std::ostream& os) : stream(os) {}
    void line(std::string_view text);  // lock, write the whole line, flush

private:
    std::ostream& stream;
    std::mutex mutex;
};

// The limits in a `go` command, split into words. Every mistake is described in `problems`, and that limit left out.
Limits parseLimits(const std::vector<std::string>& words, std::vector<std::string>& problems);

// The line that reports a finished depth.
std::string infoLine(const SearchInfo& info);

constexpr int DefaultHash = 16;  // MB

class Uci {
public:
    Uci(Table& sharedTable, Output& output) : table(sharedTable), out(output) {}
    ~Uci() { endSearch(); }  // only to be safe: run() and runOnce() never leave a search running
    void run(std::istream& in);             // until quit or end of input
    int runOnce(std::string_view command);  // for command-line use; returns the exit code

private:
    using Words = std::vector<std::string>;

    // Each returns false if the command could not be carried out, after saying why.
    bool execute(const Words& words);
    bool setPosition(const Words& words);
    bool setOption(const Words& words);
    bool setHash(const std::string& value);
    bool showPerft(const Words& words);
    bool runBench(const Words& words);
    bool runDatagen(const Words& words);
    void show();
    void go(const Words& words);
    void requestStop();  // the search ends soon after
    void endSearch();    // stops it, and waits until it has printed its answer
    bool complain(const std::string& problem);  // prints an "info string" and returns false

    Table& table;
    Output& out;
    Position pos = Position::start();
    std::vector<std::uint64_t> earlierKeys;  // fingerprints of the game's earlier positions, without `pos`
    std::unique_ptr<Searcher> searcher = std::make_unique<Searcher>(table);  // large, so on the heap
    std::atomic<bool> stop = false;
    std::thread thread;  // runs the search. Only the thread that reads the commands starts, stops or joins it.
};

}  // namespace cb
