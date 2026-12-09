#pragma once

#include <lvgl.h>

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "info_apps.h"
#include "ui_skin.h"

// Phone-like shell in one of two looks (ui_skin.h):
//   Windows Phone: lock screen with the time bottom-left, Start screen of live tiles.
//   iPhone: centred lock screen with notification cards, widgets + icon grid + dock.
// Swipe up on the lock screen to open it. Apps (assistant, weather, calendar, notes,
// news, timer, photo frame, settings) open from the tiles / icons; swipe up from the
// bottom edge or right from the left edge to go back (phone_ui.h).
//
// Server side (MCP, user-only so the LLM cannot call them):
//   self.home.set_widgets   {"widgets": "[{\"icon\":\"weather\",\"title\":\"...\",\"text\":\"...\"}]"}
//   self.home.set_photos / set_wallpaper (wallpaper.h)
// Setup/Tick run on the LVGL task with the display lock held; the setters are thread-safe.
class HomeScreen {
public:
    struct Note { std::string title, text; };
    struct Callbacks {
        std::function<void()> open_settings;
        std::function<void()> timer_done;                 // the countdown reached zero
        std::function<std::vector<Note>()> notifications; // newest first, for the lock screen
    };
    void Setup(lv_obj_t* screen, const lv_font_t* icon_font, Callbacks cb);
    // enabled: profile/local switch; idle: no conversation running. Every ~400 ms.
    void Tick(bool enabled, bool idle, bool dark);
    void SetLandscape(bool on);
    // true while the shell (lock, home, an app other than the assistant) covers the robot face
    bool covering() const { return covering_.load(); }

    bool SetWidgetsJson(const std::string& json, std::string* error);
    // RGB565 image decoded from a JPEG (takes ownership, heap_caps_free)
    void SetWallpaper(uint8_t* rgb565, int width, int height);
    void OpenAssistant();
    InfoApps& apps() { return apps_; }
    // Swipe back: to the home screen (stays there for a few seconds even if the
    // conversation that is being closed is still busy).
    void GoHome();
    void ShowLock();
    void StartLocked();   // at boot: straight to the lock screen, before the first Tick
    bool InApp() const { return enabled_ && mode_ != Mode::kHome && mode_ != Mode::kLock; }
    bool InFrame() const { return enabled_ && mode_ == Mode::kFrame; }
    bool InLock() const { return enabled_ && mode_ == Mode::kLock; }
    void OpenTimer();
    // status bar text colour for what is on screen; 0 = the robot face (caller decides)
    uint32_t StatusColor() const;

private:
    enum class Mode { kLock, kHome, kAssistant, kFrame, kTimer, kInfo };
    enum App { kAppAssistant, kAppWeather, kAppCalendar, kAppTimer, kAppNotes, kAppNews,
               kAppPhoto, kAppSettings, kAppInfo };
    struct Widget { std::string icon, title, text; };
    struct Tile {
        lv_obj_t* obj = nullptr;
        lv_obj_t* faces[2] = {nullptr, nullptr};
        int app = 0;
        int cur = 0;      // visible face
        int page = 0;     // what the visible face shows
        int32_t w = 0, h = 0;
    };

    void BuildAll();
    void DestroyAll();
    void BuildLock();
    void BuildMetro();
    void BuildIos();
    void BuildTimer();
    void BuildFrame();
    void Show(Mode mode, int info_id = -1);
    void OpenApp(int app);
    void Refresh(bool force);         // lock screen texts, tiles, widgets
    void RefreshLock();
    void FillFace(Tile& t, lv_obj_t* face, int page);
    int Pages(int app);
    void FlipNext();
    void FitWallpaper();
    void ApplyWallpaper();
    void TickTimer();
    lv_obj_t* AddWallImage(lv_obj_t* parent);
    lv_obj_t* IosIcon(lv_obj_t* parent, int app, int size, bool label);

    static void OnAppClick(lv_event_t* e);
    static void OnLockDrag(lv_event_t* e);
    static void OnFrameClick(lv_event_t* e);
    static void OnTimerButton(lv_event_t* e);

    lv_obj_t* screen_ = nullptr;
    const lv_font_t* icon_font_ = nullptr;
    Callbacks cb_;

    // lock screen
    lv_obj_t* lock_ = nullptr;
    lv_obj_t* lock_time_ = nullptr;
    lv_obj_t* lock_day_ = nullptr;
    lv_obj_t* lock_date_ = nullptr;
    lv_obj_t* lock_info_ = nullptr;   // next appointment (Metro) / notification cards (iOS)
    std::string lock_sig_;
    int32_t lock_press_y_ = 0;
    bool unlocking_ = false;

    // home screen
    lv_obj_t* home_ = nullptr;
    std::vector<Tile> tiles_;         // Metro live tiles, iOS widgets
    bool built_with_info_ = false;    // the server's widgets have a tile / card
    int flip_index_ = 0;
    int flip_ticks_ = 0;

    // apps
    lv_obj_t* frame_ = nullptr;
    lv_obj_t* frame_img_ = nullptr;
    lv_obj_t* frame_clock_ = nullptr;
    lv_obj_t* timer_ = nullptr;
    lv_obj_t* timer_label_ = nullptr;
    lv_obj_t* timer_start_label_ = nullptr;
    int timer_shown_ = -1;
    InfoApps apps_;

    Mode mode_ = Mode::kLock;
    int info_id_ = -1;
    bool enabled_ = false;
    bool landscape_ = false;
    bool dark_ = true;
    uint32_t skin_key_ = 0xFFFFFFFF;
    std::atomic<bool> covering_{false};
    uint32_t hold_home_ms_ = 0;       // GoHome(): ignore a busy device until this settles
    bool hold_home_ = false;
    int last_minute_ = -1;
    uint32_t data_key_ = 0;

    // countdown
    int64_t timer_end_ms_ = 0;        // 0 = stopped
    int timer_left_s_ = 0;

    // data from the server
    std::mutex mutex_;
    std::vector<Widget> widgets_;
    uint32_t widgets_version_ = 1;
    uint8_t* src_ = nullptr;          // decoded wallpaper (RGB565), kept to refit on rotation
    int src_w_ = 0, src_h_ = 0;
    bool wall_dirty_ = false;
    uint8_t* fit_ = nullptr;          // wallpaper scaled to the screen
    lv_image_dsc_t fit_dsc_{};
    std::vector<lv_obj_t*> wall_imgs_;   // image objects that show the wallpaper
};
