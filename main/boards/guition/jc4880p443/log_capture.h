#pragma once

#include <cstdint>
#include <string>

// Keeps the last lines of the ESP log in RAM (PSRAM ring) so the screen and the admin
// (MCP tool self.debug.get_logs) can show them. Lines still go to the serial console.
// Capture runs from boot, whether or not the on-screen log is shown.
namespace log_capture {

void Install();                 // hook esp_log once (safe to call again)
void SetEnabled(bool enabled);  // kept for callers: capture is always on now
uint32_t Sequence();            // changes whenever a new line arrives
std::string Snapshot(int max_lines);   // any task

}  // namespace log_capture
