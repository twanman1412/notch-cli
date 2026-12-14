#include <iostream>
#include <string_view>
#include <vector>

#include "notch/cli.h"

int main(int argc, char **argv) {
    const std::vector<std::string_view> args(argv + 1, argv + argc);

    return notch::run(args, std::cout, std::cerr);
}
