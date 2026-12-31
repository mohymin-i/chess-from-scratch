// chess_uci: the engine on its own, for chess programs that speak UCI (see uci.h).
#include <cstdio>
#include <iostream>
#include <string>

#include "uci.h"

int main() {
    const auto print = [](const std::string& line) {
        std::fputs((line + '\n').c_str(), stdout);
        std::fflush(stdout); // the other program waits for whole lines
    };
    print("Chess from Scratch " CHESS_VERSION ", a UCI engine: open it in a chess program");
    UciEngine engine("Chess from Scratch " CHESS_VERSION, print);
    std::string line;
    while (std::getline(std::cin, line) && engine.handle(line)) {
    }
    return 0;
}
