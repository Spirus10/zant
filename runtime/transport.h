#pragma once

#include "config.h"

#include <cstdint>
#include <string>
#include <vector>

#include <windows.h>
#include <winhttp.h>

namespace zant::runtime {

class TransportClient {
public:
    explicit TransportClient(const Config& config);
    std::vector<std::uint8_t> post_packet(const std::vector<std::uint8_t>& request_body) const;

private:
    std::wstring host_;
    std::wstring path_;
    INTERNET_PORT port_ = 0;
    bool secure_ = false;
    int timeout_ms_ = 10000;
};

}  // namespace zant::runtime
