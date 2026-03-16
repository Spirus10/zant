#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace zant::runtime {

/**
 * Packet opcodes shared between the implant runtime and the Rust teamserver.
 */
enum class PacketOpcode : std::uint8_t {
    Register = 0x00,
    FetchTask = 0x01,
    TaskResult = 0x02,
    Heartbeat = 0x03,
};

/**
 * Registration payload sent when the implant first checks in.
 */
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

/**
 * Liveness payload sent on each heartbeat interval.
 */
struct HeartbeatPayload {
    std::uint64_t sequence = 0;
    std::string status;
};

/**
 * Request payload used when polling for queued tasks.
 */
struct FetchTaskRequest {
    int want = 1;
};

/**
 * One queued task as delivered to the implant runtime.
 */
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

/**
 * Response payload carrying zero or more queued tasks.
 */
struct FetchTaskResponse {
    std::vector<TaskEnvelope> tasks;
};

/**
 * Response payload returned after a successful registration.
 */
struct RegisterResponse {
    std::string clientid;
};

/**
 * Result payload uploaded after a task completes.
 */
struct TaskResultPayload {
    std::string task_id;
    std::string status;
    std::string result_encoding;
    std::string result_data;
};

/**
 * Minimal decoded packet wrapper used by the runtime parser.
 */
struct ParsedPacket {
    PacketOpcode opcode;
    std::string clientid;
    std::string data_json;
};

/**
 * Builds a registration packet in the runtime wire format.
 */
std::vector<std::uint8_t> build_register_packet(const std::string& clientid, const RegisterPayload& payload);
/**
 * Builds a heartbeat packet in the runtime wire format.
 */
std::vector<std::uint8_t> build_heartbeat_packet(const std::string& clientid, const HeartbeatPayload& payload);
/**
 * Builds a task-fetch packet in the runtime wire format.
 */
std::vector<std::uint8_t> build_fetch_task_packet(const std::string& clientid, const FetchTaskRequest& payload);
/**
 * Builds a task-result packet in the runtime wire format.
 */
std::vector<std::uint8_t> build_task_result_packet(const std::string& clientid, const TaskResultPayload& payload);

/**
 * Parses the outer runtime packet envelope.
 */
ParsedPacket parse_packet(const std::vector<std::uint8_t>& packet_bytes);
/**
 * Parses a register response packet and extracts the assigned client identifier.
 */
RegisterResponse parse_register_response(const std::vector<std::uint8_t>& packet_bytes);
/**
 * Parses a fetch-task response packet into task envelopes.
 */
FetchTaskResponse parse_fetch_task_response(const std::vector<std::uint8_t>& packet_bytes);

}  // namespace zant::runtime
