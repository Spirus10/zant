#pragma once

#include "protocol.h"

#include <string>

namespace zant::runtime {

struct TaskExecutionResult {
    bool success = false;
    std::string result_text;
};

TaskExecutionResult execute_task(const TaskEnvelope& task);

}  // namespace zant::runtime
