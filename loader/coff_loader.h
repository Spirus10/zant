#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace zant {

/**
 * Captures the outcome of loading and invoking a relocatable COFF object.
 *
 * `success` indicates whether the object was mapped and executed without the
 * loader raising an exception. On success, `exit_code` and `output_text`
 * contain the callee's results. On failure, `error_message` contains the
 * loader or execution error.
 */
struct ExecuteCoffResult {
    bool success = false;
    int exit_code = 0;
    std::string output_text;
    std::string error_message;
};

/**
 * Reads an entire COFF object from disk into memory.
 *
 * @param path Null-terminated filesystem path to the COFF object file.
 * @return The file contents as a byte vector suitable for
 *         `execute_coff_object`.
 */
std::vector<std::uint8_t> load_file_bytes(const char* path);

/**
 * Maps, relocates, and invokes a relocatable COFF object in the current
 * process.
 *
 * The loader resolves section addresses, applies relocations, resolves
 * external imports against the host process and common system DLLs, and then
 * calls the requested entry symbol.
 *
 * @param object_bytes Raw bytes of the relocatable COFF object file.
 * @param entrypoint Symbol name to invoke. An empty value lets the loader pick
 *                   a best-effort default entry symbol.
 * @param args Serialized task argument payload. During execution the loader
 *             exposes these arguments through the exported `zant_arg*`
 *             helpers for the loaded object.
 * @return A populated `ExecuteCoffResult` describing either the successful
 *         execution result or the failure that prevented execution.
 */
ExecuteCoffResult execute_coff_object(
    const std::vector<std::uint8_t>& object_bytes,
    std::string_view entrypoint,
    const std::vector<std::uint8_t>& args);

}  // namespace zant
