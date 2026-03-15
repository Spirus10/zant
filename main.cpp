#include "runtime/config.h"
#include "runtime/runtime.h"

#include <iostream>

int main(int argc, char** argv) {
    try {
        const auto config = zant::runtime::parse_config(argc, argv);
        return zant::runtime::run_implant(config);
    } catch (const std::exception& ex) {
        std::cerr << "Runtime error: " << ex.what() << '\n';
        return 1;
    }
}
