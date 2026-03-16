#pragma once

#include "protocol.h"

#include <string>

namespace zant::runtime {

/**
 * Captures the result of executing one queued task inside the implant.
 */
struct TaskExecutionResult {
    bool success = false;
    std::string result_text;
};

/**
 * Executes one queued task envelope and returns its textual result.
 *
 * @param task Queued task delivered by the teamserver.
 * @return Success flag and result text for the task.
 */
TaskExecutionResult execute_task(const TaskEnvelope& task);

}  // namespace zant::runtime
