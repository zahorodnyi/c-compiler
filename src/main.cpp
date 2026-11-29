#include "cli.hpp"

#include <cstdlib>
#include <iostream>

int main(int argc, char* argv[]) {
    auto opts = cc::parse_cli(argc, argv);
    if (!opts) {
        return opts.error();
    }

    std::cout << "Input: " << opts->input_file << "\n";
    return EXIT_SUCCESS;
}
