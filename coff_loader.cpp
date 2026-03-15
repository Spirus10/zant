#include "loader/coff_loader.h"

#include <iostream>
#include <string>

int main(int argc, char** argv) {
    try {
        if (argc != 2 && argc != 3) {
            std::cerr << "Usage: coff_loader <path-to-obj> [entrypoint]\n";
            return 2;
        }

        const std::string entrypoint = argc == 3 ? argv[2] : "";
        const auto bytes = zant::load_file_bytes(argv[1]);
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
    } catch (const std::exception& ex) {
        std::cerr << "Loader error: " << ex.what() << '\n';
        return 1;
    }
}
