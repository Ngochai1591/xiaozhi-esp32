// Notices visitors in front of the receptionist and follows the visit.
// Face *detection* and the same-person check run on the chip (ESP-DL); no image leaves
// the board here. When someone stays in front of the screen looking at the robot, the
// device opens a conversation with a short text event; the server then takes one photo
// through the normal camera tool to recognise returning patients.
//
// A visit ends when nobody has been in view for a few seconds, or when a different person
// stands in front (face embeddings compared on the chip, never stored). The running
// conversation then ends, and the server gets an MCP notification so it can forget it:
//   {"jsonrpc":"2.0","method":"notifications/visitor",
//    "params":{"event":"arrived"|"left"|"switched","visit":N,"looking":true,"faces":1}}
#pragma once

#include <atomic>
#include <cstdint>

class EspVideo;
class RobotFaceDisplay;

class PresenceDetector {
public:
    PresenceDetector(EspVideo* camera, RobotFaceDisplay* display);
    // Returns false when face detection is not built in.
    bool Start();
    // The camera is watching now (assistant open, camera on, portrait). Thread-safe.
    bool Watching() const { return watching_.load(); }
    // Someone near looked at the robot within the last `ms`. Thread-safe.
    bool LookedWithin(uint32_t ms) const;

private:
    struct Visit;
    static void TaskEntry(void* arg);
    void Loop();
    void Notify(const char* event, int visit, bool looking, int faces);

    EspVideo* camera_;
    RobotFaceDisplay* display_;
    std::atomic<bool> watching_{false};
    std::atomic<int64_t> last_look_ms_{0};
};
