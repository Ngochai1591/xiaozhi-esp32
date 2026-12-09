#pragma once

#include <atomic>

// Phone-style quick settings from the pull-down panel, kept in NVS.
// Read from any task; written on the LVGL task.
struct QuickState {
    static QuickState& Get();
    void Load();
    void Save();
    static int AutolockMinutes(int index);   // 0 = off, then 1, 5, 15 minutes
    static constexpr int kAutolockSteps = 4;

    std::atomic<bool> mic_off{false};     // no wake word, no listening
    std::atomic<bool> silent{false};      // speaker muted (volume 0)
    std::atomic<bool> dnd{false};         // do not disturb: no greeting, no notification sound
    std::atomic<bool> camera_off{false};  // no face detection
    std::atomic<int> autolock{0};         // index for AutolockMinutes()
    std::atomic<int> volume_before{70};   // volume to restore when "silent" is turned off
    std::atomic<bool> ptt{false};         // "Chạm để nói": tap the face to talk, tap again to send
    std::atomic<int> mic_gain_x10{375};   // ES8311 mic gain in 0.1 dB ("Độ nhạy mic")
    std::atomic<int> ui_style{0};         // 0 Windows Phone (Metro), 1 iPhone (ui_skin.h)
    std::atomic<int> accent{0};           // accent colour index (ui_skin.h)
    std::atomic<bool> look_to_talk{false}; // wake word only while someone near looks at the robot
};
