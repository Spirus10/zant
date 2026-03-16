#pragma once

#include "config.h"

#include <cstdint>
#include <string>
#include <vector>

#include <windows.h>
#include <winhttp.h>

namespace zant::runtime {

/**
 * Small WinHTTP client used by the implant runtime to talk to the teamserver.
 */
class TransportClient {
public:
    /**
     * Parses and stores the destination URL and timeout settings.
     *
     * @param config Runtime configuration containing the teamserver URL.
     */
    explicit TransportClient(const Config& config);
    /**
     * Sends one packet to the teamserver and returns the raw response body.
     *
     * @param request_body Opcode-prefixed packet bytes.
     * @param extra_headers Optional CRLF-delimited headers appended to the request.
     * @return Raw response payload from the teamserver.
     */
    std::vector<std::uint8_t> post_packet(
        const std::vector<std::uint8_t>& request_body,
        const std::wstring& extra_headers = L"") const;

private:
    std::wstring host_;
    std::wstring path_;
    INTERNET_PORT port_ = 0;
    bool secure_ = false;
    int timeout_ms_ = 10000;
};

}  // namespace zant::runtime
