#pragma once

#include <lvgl.h>

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "info_apps.h"

// Phone-like home screen: big clock, info cards from the server, an app grid and a
// wallpaper that doubles as a photo frame. The robot face (the assistant) opens from the
// "Trợ lý" app, the wake word or a visitor, and the home screen comes back after a while idle.
//
// Server side (MCP, user-only so the LLM cannot call them):
//   self.home.set_widgets   {"widgets": "[{\"icon\":\"weather\",\"title\":\"29° · Mưa nhẹ\",\"text\":\"TP.HCM\"}]"}
//   self.home.set_wallpaper {"url": "https://.../photo.jpg"}
// Setup/Tick run on the LVGL task with the display lock held; the setters are thread-safe.
class HomeScreen {
public:
    struct Callbacks {
        std::function<void()> open_settings;
        std::function<void()> timer_done;   // the countdown reached zero
    };
    void Setup(lv_obj_t* screen, const lv_font_t* icon_font, Callbacks cb);
    // enabled: profile/local switch; idle: device state is Idle. Every ~400 ms.
    void Tick(bool enabled, bool idle, bool dark);
    void SetLandscape(bool on);
    // true while the home screen, the photo frame or the timer covers the robot face
    bool covering() const { return covering_.load(); }

    bool SetWidgetsJson(const std::string& json, std::string* error);
    // RGB565 image decoded from a JPEG (takes ownership, heap_caps_free)
    void SetWallpaper(uint8_t* rgb565, int width, int height);
    void OpenAssistant();   // the "Trợ lý" app
    InfoApps& apps() { return apps_; }
    // Swipe up: back to the home screen (stays there for a few seconds even if the
    // conversation that is being closed is still busy).
    void GoHome();
    // An app or the assistant covers the home screen (the home indicator is shown).
    bool InApp() const { return enabled_ && mode_ != Mode::kHome; }
    bool InFrame() const { return enabled_ && mode_ == Mode::kFrame; }
    void OpenTimer() { if (enabled_) Show(Mode::kTimer); }

private:
    enum class Mode { kHome, kAssistant, kFrame, kTimer, kInfo };
    struct Widget { std::string icon, title, text; };

    void Build();
    void RebuildWidgets();
    void Layout();
    void Show(Mode mode, int info_id = -1);
    void UpdateClock();
    void FitWallpaper();
    void TickTimer();
    static void OnApp(lv_event_t* e);
    static void OnFrameClick(lv_event_t* e);
    static void OnTimerButton(lv_event_t* e);

    lv_obj_t* screen_ = nullptr;
    const lv_font_t* icon_font_ = nullptr;
    Callbacks cb_;
    lv_obj_t* root_ = nullptr;        // home screen
    lv_obj_t* wall_ = nullptr;        // wallpaper behind the home screen
    lv_obj_t* left_ = nullptr;        // clock + date + cards
    lv_obj_t* clock_ = nullptr;
    lv_obj_t* date_ = nullptr;
    lv_obj_t* cards_ = nullptr;
    lv_obj_t* grid_ = nullptr;
    lv_obj_t* frame_ = nullptr;       // photo frame (full screen picture + small clock)
    lv_obj_t* frame_img_ = nullptr;
    lv_obj_t* frame_clock_ = nullptr;
    lv_obj_t* timer_ = nullptr;       // countdown app
    lv_obj_t* timer_label_ = nullptr;
    lv_obj_t* timer_start_label_ = nullptr;

    Mode mode_ = Mode::kHome;
    int info_id_ = -1;
    InfoApps apps_;
    std::string weather_title_;   // shown on the home screen when the server sends no cards
    bool enabled_ = false;
    bool landscape_ = false;
    bool dark_ = true;
    std::atomic<bool> covering_{false};
    uint32_t assistant_since_ = 0;    // last time the assistant was busy or opened
    uint32_t hold_home_ms_ = 0;       // GoHome(): ignore a busy device until this settles
    bool hold_home_ = false;
    int last_minute_ = -1;

    // countdown
    int timer_total_s_ = 0;
    int64_t timer_end_ms_ = 0;        // 0 = stopped
    int timer_left_s_ = 0;

    // data from the server
    std::mutex mutex_;
    std::vector<Widget> widgets_;
    bool widgets_dirty_ = true;
    uint8_t* src_ = nullptr;          // decoded wallpaper (RGB565), kept to refit on rotation
    int src_w_ = 0, src_h_ = 0;
    bool wall_dirty_ = false;
    uint8_t* fit_ = nullptr;          // wallpaper scaled to the screen
    lv_image_dsc_t fit_dsc_{};
};
