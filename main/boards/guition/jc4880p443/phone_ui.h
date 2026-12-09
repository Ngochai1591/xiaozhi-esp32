#pragma once

#include <lvgl.h>

#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "settings_panel.h"

// Phone-style chrome on top of everything (lv_layer_top):
//  - a status bar (time, quick-setting icons, notifications, conversation state, Wi-Fi).
//    Swipe it down (or tap it) for the quick panel: 12 tiles, brightness, volume and the
//    notification list.
//  - a home indicator at the bottom while an app or the assistant is open: swipe it up
//    to go back to the home screen.
//  - the power menu (hold BOOT).
// Everything runs on the LVGL task except Post(), which any task may call.
class PhoneUi {
public:
    struct Callbacks {
        SettingsPanel::Callbacks toggles;       // theme / home / landscape / logs switches
        std::function<void()> open_settings;    // full settings panel
        std::function<void()> swipe_home;       // swipe up on the home indicator
        std::function<bool()> show_home_bar;    // an app or the assistant covers the home screen
        std::function<uint32_t()> status_color; // text colour for the status bar
        std::function<void()> lock;             // power menu: screen off
        std::function<void()> reboot;           // power menu: restart
        std::function<void()> open_timer;       // "Hẹn giờ" tile
        std::function<void()> mic_changed;      // "Tắt mic" toggled (ends a running chat)
        std::function<bool()> camera_active;    // the camera is watching (privacy icon)
        std::function<void()> check_update;     // power menu: look for a new firmware now
    };

    void Setup(const lv_font_t* text_font, const lv_font_t* icon_font, Callbacks cb);
    void Relayout();          // after a rotation
    void Tick();              // every few hundred ms
    bool shade_open() const { return shade_ != nullptr; }
    void CloseShade(bool animate = true);
    void ShowPowerMenu();
    void HidePowerMenu();
    void ShowStylePicker();   // the "Giao diện" select box
    // Thread-safe. icon: "timer", "wifi", "message", "weather" or anything else.
    void Post(const std::string& icon, const std::string& title, const std::string& text,
              bool sound = true);
    // newest notifications (title, text), for the lock screen. LVGL task.
    std::vector<std::pair<std::string, std::string>> Recent(size_t max) const;

private:
    enum Tile { kWifi, kMic, kSilent, kDnd, kCamera, kDark, kLandscape, kStyle, kAutolock,
                kPtt, kLogs, kSettings, kTileCount };
    struct Note { std::string icon, title, text; };

    void OpenShade();
    void BuildShade();
    void DestroyShade();
    void SetProgress(int32_t p);    // 0 = hidden, 1000 = fully open
    void AnimateTo(int32_t target);
    void RefreshTiles();
    void RebuildNotes();
    void UpdateStatus();
    void UpdateShadeInfo();
    bool TileOn(int tile);
    std::string TileName(int tile);
    int CurrentStyle();

    static void OnTop(lv_event_t* e);
    static void OnBottom(lv_event_t* e);
    static void OnLeft(lv_event_t* e);
    static void OnPanelDrag(lv_event_t* e);
    static void OnBackdrop(lv_event_t* e);
    static void OnTile(lv_event_t* e);
    static void OnBrightness(lv_event_t* e);
    static void OnVolume(lv_event_t* e);
    static void OnPowerButton(lv_event_t* e);
    static void OnNoteClose(lv_event_t* e);
    static void OnClearNotes(lv_event_t* e);

    Callbacks cb_;
    const lv_font_t* text_font_ = nullptr;
    const lv_font_t* icon_font_ = nullptr;

    // status bar + home indicator
    lv_obj_t* top_ = nullptr;
    lv_obj_t* time_ = nullptr;
    lv_obj_t* icons_ = nullptr;
    lv_obj_t* bottom_ = nullptr;
    lv_obj_t* pill_ = nullptr;
    lv_obj_t* left_ = nullptr;      // left edge: swipe right to go back
    std::string last_time_, last_icons_;
    uint32_t last_color_ = 0;
    bool wifi_seen_ = false, wifi_was_up_ = false;

    // gesture
    int32_t press_y_ = 0;
    int32_t press_x_ = 0;
    bool dragging_ = false;
    bool pin_first_ = false;    // kiosk: this press asks for the PIN

    // quick panel
    lv_obj_t* shade_ = nullptr;     // dimmed backdrop
    lv_obj_t* panel_ = nullptr;
    lv_obj_t* shade_time_ = nullptr;
    lv_obj_t* shade_date_ = nullptr;
    lv_obj_t* shade_wifi_ = nullptr;
    lv_obj_t* volume_slider_ = nullptr;
    lv_obj_t* notes_ = nullptr;     // notification list (scrolls)
    lv_obj_t* tiles_[kTileCount] = {};
    lv_obj_t* tile_names_[kTileCount] = {};
    int32_t panel_h_ = 0;
    int32_t progress_ = 0;
    int32_t drag_from_ = 0;
    int32_t target_ = 0;
    uint32_t opened_ms_ = 0;
    lv_obj_t* power_ = nullptr;     // power menu backdrop

    // notifications
    std::mutex mutex_;
    std::vector<Note> pending_;
    bool pending_sound_ = false;
    std::vector<Note> notes_list_;  // newest first
    int unread_ = 0;
};
