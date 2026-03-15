#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace zant {

struct ExecuteCoffResult {
    bool success = false;
    int exit_code = 0;
    std::string output_text;
    std::string error_message;
};

std::vector<std::uint8_t> load_file_bytes(const char* path);

ExecuteCoffResult execute_coff_object(
    const std::vector<std::uint8_t>& object_bytes,
    std::string_view entrypoint,
    const std::vector<std::uint8_t>& args);

}  // namespace zant
