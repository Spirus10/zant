#pragma once

#include <string>

namespace zant::runtime {

struct Config {
    std::string teamserver_url = "http://127.0.0.1:42069/packet";
    int heartbeat_interval_seconds = 30;
    int poll_interval_seconds = 5;
    int request_timeout_seconds = 10;
    std::string clientid_path;
    bool run_once = false;
};

Config parse_config(int argc, char** argv);

}  // namespace zant::runtime
