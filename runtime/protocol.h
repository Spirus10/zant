#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace zant::runtime {

enum class PacketOpcode : std::uint8_t {
    Register = 0x00,
    FetchTask = 0x01,
    TaskResult = 0x02,
    Heartbeat = 0x03,
};

struct RegisterPayload {
    std::string implant_type;
    int protocol_version = 1;
    std::string hostname;
    std::string username;
    std::uint32_t pid = 0;
    std::string process_name;
    std::string os;
    std::string arch;
};

struct HeartbeatPayload {
    std::uint64_t sequence = 0;
    std::string status;
};

struct FetchTaskRequest {
    int want = 1;
};

struct TaskEnvelope {
    std::string task_id;
    std::string task_type;
    std::string object_name;
    std::string entrypoint;
    std::string object_encoding;
    std::string object_data;
    std::string args_encoding;
    std::string args_data;
};

struct FetchTaskResponse {
    std::vector<TaskEnvelope> tasks;
};

struct TaskResultPayload {
    std::string task_id;
    std::string status;
    std::string result_encoding;
    std::string result_data;
};

struct ParsedPacket {
    PacketOpcode opcode;
    std::string clientid;
    std::string data_json;
};

std::vector<std::uint8_t> build_register_packet(const std::string& clientid, const RegisterPayload& payload);
std::vector<std::uint8_t> build_heartbeat_packet(const std::string& clientid, const HeartbeatPayload& payload);
std::vector<std::uint8_t> build_fetch_task_packet(const std::string& clientid, const FetchTaskRequest& payload);
std::vector<std::uint8_t> build_task_result_packet(const std::string& clientid, const TaskResultPayload& payload);

ParsedPacket parse_packet(const std::vector<std::uint8_t>& packet_bytes);
FetchTaskResponse parse_fetch_task_response(const std::vector<std::uint8_t>& packet_bytes);

}  // namespace zant::runtime
