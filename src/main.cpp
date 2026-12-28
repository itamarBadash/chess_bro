#include "uci.h"

#include <iostream>
#include <string>

int main(int argc, char** argv) {
    cb::Output out(std::cout);
    cb::Uci uci(out);
    if (argc == 1) {
        uci.run(std::cin);
        return 0;
    }
    std::string command;  // all the arguments, as one line
    for (int i = 1; i < argc; ++i) command.append(argv[i]).append(" ");
    return uci.runOnce(command);
}
