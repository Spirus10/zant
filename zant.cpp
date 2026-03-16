// Starts the unified Zant CLI for local COFF loading and runtime execution.

#include "loader/coff_loader.h"
#include "runtime/config.h"
#include "runtime/runtime.h"

#include <iostream>
#include <string>

namespace {

void print_usage() {
    std::cerr
        << "Usage:\n"
        << "  zant load <path-to-obj> [entrypoint]\n"
        << "  zant run [runtime options]\n"
        << "  zant <path-to-obj> [entrypoint]\n";
}

int run_loader_command(int argc, char** argv, int arg_index) {
    const int remaining = argc - arg_index;
    if (remaining != 1 && remaining != 2) {
        print_usage();
        return 2;
    }

    const std::string entrypoint = remaining == 2 ? argv[arg_index + 1] : "";
    const auto bytes = zant::load_file_bytes(argv[arg_index]);
    const auto result = zant::execute_coff_object(bytes, entrypoint, {});

    if (!result.success) {
        std::cerr << "Loader error: " << result.error_message << '\n';
        return 1;
    }

    if (!result.output_text.empty()) {
        std::cout << result.output_text << '\n';
    } else {
        std::cout << "Entry point returned " << result.exit_code << '\n';
    }

    return 0;
}

int run_runtime_command(int argc, char** argv) {
    const auto config = zant::runtime::parse_config(argc, argv);
    return zant::runtime::run_implant(config);
}

}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 2) {
            print_usage();
            return 2;
        }

        const std::string command = argv[1];
        if (command == "load") {
            return run_loader_command(argc, argv, 2);
        }

        if (command == "run") {
            return run_runtime_command(argc - 1, argv + 1);
        }

        if (command == "-h" || command == "--help" || command == "help") {
            print_usage();
            return 0;
        }

        return run_loader_command(argc, argv, 1);
    } catch (const std::exception& ex) {
        std::cerr << "Zant error: " << ex.what() << '\n';
        return 1;
    }
}
