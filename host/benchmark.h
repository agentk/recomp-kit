#pragma once
#include <atomic>

// The SDL pump requests a single readback. Only the renderer consumes it.
inline std::atomic<bool> host_capture_next{false};
