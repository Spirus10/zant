// Decodes queued task payloads and dispatches them to the COFF loader.

#include "tasks.h"

#include "../loader/coff_loader.h"

#include <stdexcept>
#include <vector>

#include <windows.h>
#include <wincrypt.h>

#pragma comment(lib, "crypt32.lib")

namespace zant::runtime {

namespace {

// Uses the Windows base64 helper so the runtime can stay CRT-lightweight.
std::vector<std::uint8_t> base64_decode(const std::string& input) {
    DWORD size = 0;
    if (!CryptStringToBinaryA(input.c_str(),
                              static_cast<DWORD>(input.size()),
                              CRYPT_STRING_BASE64,
                              nullptr,
                              &size,
                              nullptr,
                              nullptr)) {
        throw std::runtime_error("failed to decode base64 payload");
    }

    std::vector<std::uint8_t> bytes(size);
    if (!CryptStringToBinaryA(input.c_str(),
                              static_cast<DWORD>(input.size()),
                              CRYPT_STRING_BASE64,
                              bytes.data(),
                              &size,
                              nullptr,
                              nullptr)) {
        throw std::runtime_error("failed to decode base64 payload");
    }
    bytes.resize(size);
    return bytes;
}

}  // namespace

/**
 * Executes one queued task envelope.
 *
 * @param task Queued task delivered by the teamserver.
 * @return Success flag and textual result for the task.
 */
TaskExecutionResult execute_task(const TaskEnvelope& task) {
    if (task.task_type != "execute_coff") {
        return {false, "unsupported task type: " + task.task_type};
    }

    if (task.object_encoding != "base64") {
        return {false, "unsupported object encoding: " + task.object_encoding};
    }

    if (task.args_encoding != "base64") {
        return {false, "unsupported args encoding: " + task.args_encoding};
    }

    try {
        const auto object_bytes = base64_decode(task.object_data);
        const auto args = task.args_data.empty() ? std::vector<std::uint8_t>{} : base64_decode(task.args_data);
        const auto result = zant::execute_coff_object(object_bytes, task.entrypoint, args);
        if (!result.success) {
            return {false, result.error_message};
        }

        if (!result.output_text.empty()) {
            return {true, result.output_text};
        }

        return {true, "Entry point returned " + std::to_string(result.exit_code)};
    } catch (const std::exception& ex) {
        return {false, ex.what()};
    }
}

}  // namespace zant::runtime
