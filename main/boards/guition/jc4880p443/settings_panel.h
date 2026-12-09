#pragma once

#include <lvgl.h>

#include <functional>

// On-screen settings for staff: volume, brightness, Wi-Fi, on-screen log.
// Opened by holding the top bar for a few seconds. All methods run with the
// display lock held (LVGL callbacks or DisplayLockGuard).
class SettingsPanel {
public:
    struct Callbacks {
        std::function<bool()> get_show_logs;
        std::function<void(bool)> set_show_logs;
        std::function<void()> reset_wifi;  // reboot into Wi-Fi setup
        std::function<bool()> get_dark;
        std::function<void(bool)> set_dark;
        std::function<bool()> get_home;
        std::function<void(bool)> set_home;
        std::function<bool()> get_landscape;
        std::function<void(bool)> set_landscape;
    };

    explicit SettingsPanel(Callbacks callbacks) : cb_(std::move(callbacks)) {}

    void Open(const lv_font_t* font);
    void Close();
    bool IsOpen() const { return root_ != nullptr; }
    // Called from the display's timer: refreshes Wi-Fi info, closes when unused.
    void Tick();

private:
    static void OnVolume(lv_event_t* e);
    static void OnBrightness(lv_event_t* e);
    static void OnLogs(lv_event_t* e);
    static void OnMicGain(lv_event_t* e);
    static void OnMicGainDone(lv_event_t* e);
    static void OnStyle(lv_event_t* e);
    static void OnAccent(lv_event_t* e);
    static void OnKiosk(lv_event_t* e);
    int CurrentStyle();
    static void OnDark(lv_event_t* e);
    static void OnLandscape(lv_event_t* e);
    static void OnHome(lv_event_t* e);
    static void OnWifi(lv_event_t* e);
    static void OnClose(lv_event_t* e);

    lv_obj_t* MakeRow(lv_obj_t* parent);
    lv_obj_t* MakeButton(lv_obj_t* parent, const char* text, uint32_t color, lv_event_cb_t cb);
    void UpdateWifiInfo();

    Callbacks cb_;
    lv_obj_t* root_ = nullptr;
    lv_obj_t* volume_value_ = nullptr;
    lv_obj_t* brightness_value_ = nullptr;
    lv_obj_t* mic_value_ = nullptr;
    lv_obj_t* style_dd_ = nullptr;
    lv_obj_t* accents_ = nullptr;
    lv_obj_t* kiosk_sw_ = nullptr;
    lv_obj_t* wifi_label_ = nullptr;
    lv_obj_t* wifi_button_label_ = nullptr;
    bool wifi_armed_ = false;  // first tap arms, second tap resets
    uint32_t wifi_armed_ms_ = 0;
    uint32_t last_wifi_update_ms_ = 0;
    uint32_t opened_ms_ = 0;
};
