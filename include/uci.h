#pragma once

#include "position.h"

#include <istream>
#include <mutex>
#include <ostream>
#include <string>
#include <string_view>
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

class Uci {
public:
    explicit Uci(Output& output) : out(output) {}
    void run(std::istream& in);             // until quit or end of input
    int runOnce(std::string_view command);  // for command-line use; returns the exit code

private:
    using Words = std::vector<std::string>;

    // Each returns false if the command could not be carried out, after saying why.
    bool execute(const Words& words);
    bool setPosition(const Words& words);
    bool setOption(const Words& words);
    bool showPerft(const Words& words);
    void show();
    bool complain(const std::string& problem);  // prints an "info string" and returns false

    Output& out;
    Position pos = Position::start();
};

}  // namespace cb
