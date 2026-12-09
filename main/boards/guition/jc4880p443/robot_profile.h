#pragma once

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

// What the robot does on this device, set per agent (role) from the server with the
// MCP tool self.robot.set_profile and remembered in NVS. Defaults = clinic receptionist.
//
// JSON (every field optional):
// {
//   "greet": true,              // greet a visitor who stops in front of the camera
//   "camera_notice": true,      // "Có camera nhận diện..." line at the bottom
//   "lip_sync": true,           // mouth follows the loudness of the voice
//   "idle_info": "Giờ khám: 7:00 - 17:00",   // card shown while idle (\n for a new line)
//   "buttons": [ {"label": "Giờ khám", "say": "Phòng khám mở cửa lúc mấy giờ?"} ],  // max 4
//   "sleep": {"from": "21:00", "to": "06:30"}, // screen off + no greeting; null = never
//   "orientation": "landscape",  // "portrait" | "landscape" | "landscape_flip"; absent = local setting
//   "home": true,                // phone-like home screen; the assistant opens from an app; absent = local setting
//   "ui_style": "metro",         // "metro" (Windows Phone) | "ios" (iPhone); absent = local setting
//   "kiosk_pin": "2468"          // 4-8 digits: quick panel, settings and power menu ask for it; absent = local setting
// }
struct QuickButton {
    std::string label;
    std::string say;    // sent to the server as if the visitor said it
};

struct RobotProfile {
    bool greet = true;
    bool camera_notice = true;
    bool lip_sync = true;
    std::string idle_info;
    std::vector<QuickButton> buttons;
    int sleep_from = -1;   // minutes after midnight, -1 = no sleep
    int sleep_to = -1;
    int orientation = -1;  // -1 = not set (use the local setting), 0 portrait, 1 landscape, 2 landscape flipped
    int home = -1;         // -1 = not set (local setting), 0 off, 1 on
    int ui_style = -1;     // -1 = not set (local setting), 0 metro, 1 ios
    std::string kiosk_pin; // empty = not set (local setting, kiosk.h)
};

class RobotProfileStore {
public:
    static RobotProfileStore& Instance();
    void Load();                                     // from NVS (call once at boot)
    // Parses and saves. Returns false (and keeps the old profile) on bad JSON.
    bool SetFromJson(const std::string& json, std::string* error);
    RobotProfile Get();
    uint32_t version() const { return version_.load(); }   // changes on every update
    bool greet() { return greet_.load(); }                 // lock-free for the camera task
    bool lip_sync() { return lip_sync_.load(); }            // lock-free for the display timer
    int orientation() { return orientation_.load(); }
    int home() { return home_.load(); }
    int ui_style() { return ui_style_.load(); }

private:
    bool Parse(const std::string& json, RobotProfile& out, std::string* error);
    std::mutex mutex_;
    RobotProfile profile_;
    std::atomic<uint32_t> version_{1};
    std::atomic<bool> greet_{true};
    std::atomic<bool> lip_sync_{true};
    std::atomic<int> orientation_{-1};
    std::atomic<int> home_{-1};
    std::atomic<int> ui_style_{-1};
};
