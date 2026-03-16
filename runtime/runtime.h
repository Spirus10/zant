#pragma once

#include "config.h"

namespace zant::runtime {

/**
 * Runs the implant registration, heartbeat, and task execution loop.
 *
 * @param config Runtime configuration describing transport and timing.
 * @return Process exit code for the implant host.
 */
int run_implant(const Config& config);

}  // namespace zant::runtime
