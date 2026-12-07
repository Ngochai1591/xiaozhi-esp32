#pragma once

#include <lvgl.h>

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

// Extra on-screen features driven by the robot profile (robot_profile.h):
// idle info card + quick buttons, QR code card, and the night sleep schedule.
// Setup/Tick run on the LVGL task with the display lock held; ShowQr is thread-safe.
class ExtrasUi {
public:
    struct Hooks {
        lv_obj_t* screen;
        lv_obj_t* face;
        lv_obj_t* emoji_box;
        lv_obj_t* bottom_bar;
        lv_obj_t* notice;
    };
    void Setup(const Hooks& hooks);
    // idle: device state is Idle; dark: dark theme. Called every ~400 ms.
    void Tick(bool idle, bool dark);
    void ShowQr(const std::string& text, const std::string& caption, int seconds);
    void HideQr();
    bool sleeping() const { return sleeping_.load(); }
    void SetLandscape(bool on);

private:
    void Rebuild(bool dark);
    void UpdateSleep(bool idle);
    void SetIdleBoxVisible(bool on);
    static void OnButton(lv_event_t* e);
    static void OnQrClick(lv_event_t* e);
    void DrawQr(const std::string& text);
    static constexpr int kQrPx = 280;
    void* qr_buf_ = nullptr;

    Hooks h_{};
    lv_obj_t* idle_box_ = nullptr;
    lv_obj_t* info_label_ = nullptr;
    lv_obj_t* buttons_row_ = nullptr;
    lv_obj_t* qr_card_ = nullptr;
    lv_obj_t* qr_ = nullptr;
    lv_obj_t* qr_caption_ = nullptr;
    std::vector<std::string> says_;
    uint32_t profile_version_ = 0;
    bool built_dark_ = false;
    bool has_idle_content_ = false;
    bool idle_box_on_ = false;
    bool hid_bottom_bar_ = false;
    std::atomic<bool> sleeping_{false};
    uint32_t qr_hide_at_ = 0;
    bool qr_on_ = false;
    bool landscape_ = false;

    std::mutex qr_mutex_;
    bool qr_pending_ = false;
    bool qr_hide_pending_ = false;
    std::string qr_text_, qr_caption_text_;
    int qr_seconds_ = 60;
};
