#pragma once

#include <cstdint>
#include <string>

// Keeps the last lines of the ESP log in RAM so the screen can show them.
// Lines still go to the serial console as before.
namespace log_capture {

void Install();                 // hook esp_log once (safe to call again)
void SetEnabled(bool enabled);  // capture only while the on-screen log is shown
uint32_t Sequence();            // changes whenever a new line arrives
std::string Snapshot(int max_lines);

}  // namespace log_capture
