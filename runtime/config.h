#pragma once

#include <string>

namespace zant::runtime {

/**
 * Runtime configuration derived from command-line flags.
 */
struct Config {
    std::string teamserver_url = "http://127.0.0.1:42069/packet";
    int heartbeat_interval_seconds = 30;
    int poll_interval_seconds = 5;
    int request_timeout_seconds = 10;
    std::string clientid_path;
    bool run_once = false;
};

/**
 * Parses command-line arguments into a validated runtime configuration.
 *
 * @param argc Argument count passed to `main`.
 * @param argv Argument vector passed to `main`.
 * @return Parsed runtime configuration.
 */
Config parse_config(int argc, char** argv);

}  // namespace zant::runtime
