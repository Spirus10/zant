// Parses the implant runtime command line into a validated configuration.

#include "config.h"

#include <stdexcept>
#include <string>

#include <windows.h>

namespace zant::runtime {

namespace {

// Chooses the default persistent client identifier location under ProgramData.
std::string default_clientid_path() {
    char buffer[MAX_PATH] = {0};
    const auto len = GetEnvironmentVariableA("ProgramData", buffer, static_cast<DWORD>(std::size(buffer)));
    if (len > 0 && len < std::size(buffer)) {
        return std::string(buffer, len) + "\\zant\\clientid.txt";
    }

    return "clientid.txt";
}

// Reuses `std::stoi` while enforcing the positive-only semantics of the timing flags.
int parse_positive_int(const std::string& value, const char* name) {
    const auto parsed = std::stoi(value);
    if (parsed <= 0) {
        throw std::runtime_error(std::string(name) + " must be positive");
    }
    return parsed;
}

}  // namespace

/**
 * Parses all supported runtime command-line switches.
 *
 * @param argc Argument count passed to `main`.
 * @param argv Argument vector passed to `main`.
 * @return Populated runtime configuration.
 */
Config parse_config(int argc, char** argv) {
    Config config{};
    config.clientid_path = default_clientid_path();

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto require_value = [&](const char* name) -> std::string {
            if (i + 1 >= argc) {
                throw std::runtime_error(std::string("missing value for ") + name);
            }
            return argv[++i];
        };

        if (arg == "--url") {
            config.teamserver_url = require_value("--url");
        } else if (arg == "--heartbeat-seconds") {
            config.heartbeat_interval_seconds =
                parse_positive_int(require_value("--heartbeat-seconds"), "heartbeat interval");
        } else if (arg == "--poll-seconds") {
            config.poll_interval_seconds =
                parse_positive_int(require_value("--poll-seconds"), "poll interval");
        } else if (arg == "--timeout-seconds") {
            config.request_timeout_seconds =
                parse_positive_int(require_value("--timeout-seconds"), "request timeout");
        } else if (arg == "--clientid-path") {
            config.clientid_path = require_value("--clientid-path");
        } else if (arg == "--once") {
            config.run_once = true;
        } else {
            throw std::runtime_error("unknown argument: " + arg);
        }
    }

    return config;
}

}  // namespace zant::runtime
