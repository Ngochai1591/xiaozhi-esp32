// Robot-receptionist face for the JC4880P443 (480x800 portrait).
// Draws two big eyes and a mouth with plain LVGL objects (no image assets),
// driven by the device state and the LLM emotion. Reuses LcdDisplay's labels
// (status, subtitle, notification) and restyles them as a light "clinic" theme.
#pragma once

#include "display/lcd_display.h"

#include "settings_panel.h"
#include "extras_ui.h"
#include "home_screen.h"
#include "phone_ui.h"

#include <atomic>
#include <vector>
#include <functional>
#include <memory>
#include <string>

class RobotFaceDisplay : public MipiLcdDisplay {
public:
    using MipiLcdDisplay::MipiLcdDisplay;
    ~RobotFaceDisplay();

    void SetupUI() override;
    bool SetEmotion(const char* emotion) override;
    void SetStatus(const char* status) override;
    using LvglDisplay::ShowNotification;
    void ShowNotification(const char* notification, int duration_ms = 3000) override;
    void SetChatMessage(const char* role, const char* content) override;
    void SetPreviewImage(std::unique_ptr<LvglImage> image) override;
    void SetTheme(Theme* theme) override;
    // Name shown in the top bar and the idle status chip.
    void SetRobotName(const std::string& name);
    // Where the eyes should look, -1..1 on each axis (0,0 = straight ahead).
    // Thread-safe; the face eases towards it.
    void LookAt(float x, float y);
    // Staff/debug: show the live ESP log instead of the face. Thread-safe,
    // remembered across reboots.
    void SetShowLogs(bool on);
    bool show_logs() const { return show_logs_.load(); }
    // What "Đổi Wi-Fi" in the settings panel does (the board reboots into setup).
    // QR code card (thread-safe). seconds: how long it stays.
    void ShowQr(const std::string& text, const std::string& caption, int seconds) { extras_.ShowQr(text, caption, seconds); }
    void HideQr() { extras_.HideQr(); }
    // Night sleep from the robot profile: screen off, no greeting.
    bool IsSleeping() const { return sched_off_.load(); }   // screen off outside clinic hours
    // Landscape: profile "orientation" or the "Màn hình ngang" switch in the settings panel.
    bool IsLandscape() const { return landscape_.load(); }
    // Phone-like home screen (home_screen.h). Thread-safe.
    bool SetHomeWidgets(const std::string& json, std::string* error) { return home_.SetWidgetsJson(json, error); }
    void SetWallpaper(uint8_t* rgb565, int w, int h) { home_.SetWallpaper(rgb565, w, h); }
    // Stand-alone apps (info_apps.h). Thread-safe.
    InfoApps& apps() { return home_.apps(); }
    // Power button (BOOT). Thread-safe; applied on the LVGL task.
    void ToggleLock() { lock_req_ = locked_.load() ? 0 : 1; }
    void RequestPowerMenu() { power_req_ = true; }
    bool IsLocked() const { return locked_.load(); }
    // Ends a running conversation (aborts the answer, stops listening). Thread-safe.
    void RequestEndChat() { end_chat_req_ = true; }
    // How long nobody has touched the screen. Thread-safe.
    uint32_t InactiveMs() const { return inactive_ms_.load(); }
    // Notification in the pull-down panel. Thread-safe.
    void Notify(const std::string& icon, const std::string& title, const std::string& text,
                bool sound = true) { phone_.Post(icon, title, text, sound); }
    // The assistant listens (wake word, visitor greeting) only while its app is open
    // and the screen is on.
    bool AssistantOpen() const { return !locked_.load() && !home_.covering(); }
    // Opens the settings panel (also: hold the top of the screen 3 s).
    void OpenSettings();
    void SetWifiResetHandler(std::function<void()> handler) { wifi_reset_ = std::move(handler); }
    // What the "Giao diện tối" switch does (the board changes the theme on the main task).
    void SetThemeSwitchHandler(std::function<void(bool)> handler) { theme_switch_ = std::move(handler); }

private:
    enum class Eyes { kOpen, kWide, kHappy, kClosed, kConfused, kThinking, kSad };
    enum class Mouth { kSmile, kBigSmile, kTalk, kFlat, kOh, kSleep };
    struct Look {
        Eyes eyes = Eyes::kOpen;
        Mouth mouth = Mouth::kSmile;
        bool blush = false;
        bool bars = false;
        bool dots = false;
        bool zz = false;
        uint32_t dot_color = 0x2E9E6A;
        bool operator==(const Look& o) const {
            return eyes == o.eyes && mouth == o.mouth && blush == o.blush && bars == o.bars &&
                   dots == o.dots && zz == o.zz && dot_color == o.dot_color;
        }
    };

    static void TimerCb(lv_timer_t* timer);
    void Tick();
    Look ComputeLook() const;
    void ApplyLook(const Look& look);
    void ApplyStyle();
    const void* PaletteFor() const;  // light or dark colours for the current theme
    lv_obj_t* MakeBox(lv_obj_t* parent, int w, int h, uint32_t color, int radius);
    lv_obj_t* MakeArc(lv_obj_t* parent, int size, int width, int start, int end);

    lv_obj_t* face_ = nullptr;
    lv_obj_t* eyes_row_ = nullptr;
    lv_obj_t* eye_[2] = {};
    lv_obj_t* eye_hi_[2] = {};
    lv_obj_t* eye_arc_[2] = {};
    lv_obj_t* blush_[2] = {};
    lv_obj_t* mouth_box_ = nullptr;
    lv_obj_t* mouth_smile_ = nullptr;
    lv_obj_t* mouth_big_ = nullptr;
    lv_obj_t* mouth_talk_ = nullptr;
    lv_obj_t* mouth_flat_ = nullptr;
    lv_obj_t* mouth_oh_ = nullptr;
    lv_obj_t* bars_row_ = nullptr;
    lv_obj_t* bar_[5] = {};
    lv_obj_t* dots_row_ = nullptr;
    lv_obj_t* dot_[3] = {};
    lv_obj_t* zz_[2] = {};
    lv_obj_t* chip_ = nullptr;
    lv_obj_t* chip_dot_ = nullptr;
    lv_obj_t* clock_label_ = nullptr;
    lv_obj_t* name_label_ = nullptr;
    lv_obj_t* speaker_label_ = nullptr;  // small line above the subtitle: who is speaking
    lv_obj_t* notice_label_ = nullptr;
    lv_timer_t* timer_ = nullptr;

    std::string emotion_ = "neutral";
    std::string robot_name_;
    std::string last_role_;
    void UpdateSpeakerLabel();
    static const char* ToVietnamese(const char* text);
    // Emoji-pack mode: when the assets carry an emoji pack (made in the admin's
    // theme generator), its images replace the drawn face.
    std::string ImageNameFor(const Look& look) const;
    bool HasImage(const std::string& name);
    void ShowImageFace(bool on);
    bool image_mode_ = false;
    std::string shown_image_;
    std::string probed_name_;
    bool probed_ok_ = false;
    Look look_;
    bool look_applied_ = false;
    int eye_h_[2] = {136, 136};
    uint32_t next_blink_ms_ = 0;
    uint32_t blink_start_ms_ = 0;
    int base_tx_ = 0, base_ty_ = 0;           // eye offset of the current look
    std::atomic<int> gaze_x_{0}, gaze_y_{0};   // target, in 1/1000
    float cur_gaze_x_ = 0, cur_gaze_y_ = 0;
    int applied_tx_ = 0, applied_ty_ = 0;

    // Log view and settings panel (hold the top bar to open the settings).
    static void TouchEvent(lv_event_t* e);
    bool touch_hooked_ = false;
    lv_indev_t* touch_indev_ = nullptr;   // polled for presses in progress (see Tick)
    void TickPanels();
    lv_obj_t* log_panel_ = nullptr;
    lv_obj_t* log_label_ = nullptr;
    std::atomic<bool> show_logs_{false};
    bool logs_visible_ = false;
    uint32_t log_seq_shown_ = 0;
    uint32_t panel_ticks_ = 0;
    uint32_t press_start_ms_ = 0;
    lv_point_t press_pt_ = {0, 0};
    lv_obj_t* ptt_hint_ = nullptr;     // "Chạm để nói" hint on the face
    std::string ptt_text_;
    void OnFaceTap();
    bool HomeEnabled();
    bool press_fired_ = false;
    std::unique_ptr<SettingsPanel> settings_;
    std::function<void()> wifi_reset_;
    std::function<void(bool)> theme_switch_;
    std::atomic<uint32_t> inactive_ms_{0};
    std::atomic<bool> end_chat_req_{false};
    uint32_t listen_start_ms_ = 0;    // this listening turn started (cap: LISTEN_MAX_MS)
    bool listen_capped_ = false;
    std::atomic<bool> sched_off_{false};   // turned off by the clinic-hours schedule
    bool InSleepWindow() const;
    ExtrasUi extras_;
    void ApplyOrientation(int orient);
    void Relayout();
    std::atomic<bool> landscape_{false};
    std::atomic<int> local_orient_{0};
    std::atomic<int> local_home_{0};
    HomeScreen home_;
    PhoneUi phone_;
    uint32_t end_chat_ms_ = 0;        // swipe up: end the conversation (speaking -> abort -> close)
    bool end_chat_aborted_ = false;
    void TickEndChat();
    void ApplyLock(bool on);
    void TickQuick();
    void ShowUpgradeCover();
    lv_obj_t* upgrade_cover_ = nullptr;   // still screen during an OTA update
    std::vector<lv_obj_t*> upgrade_hidden_;   // hidden under the cover (shown again if the update fails)
    lv_obj_t* upgrade_label_ = nullptr;
    lv_obj_t* upgrade_bar_ = nullptr;
    int upgrade_shown_ = -1;
    std::atomic<int> upgrade_percent_{0};
    bool mic_end_sent_ = false;
    uint32_t awake_ms_ = 0;          // screen turned on (auto screen-off counts from here too)
    std::atomic<int> lock_req_{-1};
    std::atomic<bool> power_req_{false};
    std::atomic<bool> locked_{false};
    lv_obj_t* lock_cover_ = nullptr;   // black, swallows touches while the screen is off
    int applied_orient_ = 0;
    float mouth_h_ = 14.0f;
};
