#include "robot_face_display.h"

#include "application.h"
#include "assets/lang_config.h"
#include "settings.h"
#include "lvgl_theme.h"
#include "config.h"
#include "log_capture.h"
#include "robot_profile.h"
#include "board.h"
#include "backlight.h"
#include "quick_state.h"
#include "kiosk.h"
#include "update_checker.h"

#include <esp_log.h>

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>

// Be Vietnam Pro (OFL), full Vietnamese, uncompressed (lv_font_conv --no-compress).
// font_bvp_30_4 is the theme text font (BUILTIN_TEXT_FONT); 16 px for the log view.
LV_FONT_DECLARE(font_bvp_16_4);

namespace {


constexpr uint32_t kNavy = 0x13304D;
constexpr uint32_t kBackground = 0xF5F8FB;
constexpr uint32_t kSleepBackground = 0xE4EAF0;
constexpr uint32_t kCardBorder = 0xDCE4EC;
constexpr uint32_t kMuted = 0x55687C;
constexpr uint32_t kAccent = 0x0E7C86;
constexpr uint32_t kBlush = 0xF7C0B8;
constexpr uint32_t kGreen = 0x2E9E6A;
constexpr uint32_t kAmber = 0xD08A1E;
constexpr uint32_t kGrey = 0x8A99A8;
constexpr uint32_t kRed = 0xC0392B;

// Colours that change with the light/dark theme (dark = black visor, glowing eyes).
struct Palette {
    uint32_t ink;          // eyes, mouth, text
    uint32_t bg;           // screen
    uint32_t sleep_bg;
    uint32_t card;         // subtitle card + status chip
    uint32_t card_border;
    uint32_t muted;
    bool glow;             // soft glow around the eyes and mouth
};
constexpr Palette kLightPalette = {0x13304D, 0xF5F8FB, 0xE4EAF0, 0xFFFFFF, 0xDCE4EC, 0x55687C, false};
constexpr Palette kDarkPalette  = {0x5EEAD4, 0x05070C, 0x05070C, 0x111827, 0x1F2A3C, 0x8A9BB0, true};

enum class Feeling { kNeutral, kHappy, kConfused, kThinking, kSleepy, kSad, kSurprised };

Feeling Classify(const std::string& e) {
    static const char* happy[] = {"happy", "laughing", "funny", "loving", "winking", "relaxed",
                                  "delicious", "kissy", "cool", "silly", "confident"};
    static const char* confused[] = {"angry", "confused", "embarrassed"};
    static const char* sad[] = {"sad", "crying"};
    static const char* surprised[] = {"surprised", "shocked"};
    for (auto s : happy) if (e == s) return Feeling::kHappy;
    for (auto s : sad) if (e == s) return Feeling::kSad;
    for (auto s : surprised) if (e == s) return Feeling::kSurprised;
    for (auto s : confused) if (e == s) return Feeling::kConfused;
    if (e == "thinking") return Feeling::kThinking;
    if (e == "sleepy") return Feeling::kSleepy;
    return Feeling::kNeutral;
}

bool IsClock(const char* s) {
    return s != nullptr && strlen(s) == 5 && isdigit((unsigned char)s[0]) &&
           isdigit((unsigned char)s[1]) && s[2] == ':' && isdigit((unsigned char)s[3]) &&
           isdigit((unsigned char)s[4]);
}

}  // namespace

RobotFaceDisplay::~RobotFaceDisplay() {
    if (timer_ != nullptr) {
        DisplayLockGuard lock(this);
        lv_timer_delete(timer_);
        timer_ = nullptr;
    }
}

lv_obj_t* RobotFaceDisplay::MakeBox(lv_obj_t* parent, int w, int h, uint32_t color, int radius) {
    lv_obj_t* obj = lv_obj_create(parent);
    lv_obj_set_size(obj, w, h);
    lv_obj_set_style_radius(obj, radius, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_pad_all(obj, 0, 0);
    lv_obj_set_style_bg_color(obj, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_width(obj, 0, 0);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    return obj;
}

lv_obj_t* RobotFaceDisplay::MakeArc(lv_obj_t* parent, int size, int width, int start, int end) {
    lv_obj_t* arc = lv_arc_create(parent);
    lv_obj_set_size(arc, size, size);
    lv_obj_remove_style(arc, nullptr, LV_PART_KNOB);
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(arc, 0, 0);
    lv_obj_set_style_bg_opa(arc, LV_OPA_TRANSP, 0);
    lv_arc_set_bg_angles(arc, start, end);
    lv_obj_set_style_arc_width(arc, width, LV_PART_MAIN);
    lv_obj_set_style_arc_color(arc, lv_color_hex(kNavy), LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(arc, true, LV_PART_MAIN);
    lv_obj_set_style_arc_opa(arc, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_arc_opa(arc, LV_OPA_TRANSP, LV_PART_INDICATOR);
    return arc;
}

void RobotFaceDisplay::SetupUI() {
    if (setup_ui_called_) {
        return;
    }
    LcdDisplay::SetupUI();  // creates the shared labels (status, subtitle, popups)

    // Dark by default: a full flash (merged-binary.bin at 0x0) wipes the NVS, so a device
    // without a saved choice starts dark; a choice made later is kept.
    {
        Settings display_settings("display", false);
        if (display_settings.GetString("theme").empty()) {
            auto* dark = LvglThemeManager::GetInstance().GetTheme("dark");
            if (dark != nullptr) LcdDisplay::SetTheme(dark);
        }
    }

    DisplayLockGuard lock(this);
    lv_obj_t* screen = lv_screen_active();
    // Nothing on this screen should scroll (the scaled notice label is wider than
    // the screen in layout terms and would otherwise make it scrollable).
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scrollbar_mode(screen, LV_SCROLLBAR_MODE_OFF);
    if (container_) lv_obj_remove_flag(container_, LV_OBJ_FLAG_SCROLLABLE);

    // ---- Face -------------------------------------------------------------
    face_ = lv_obj_create(screen);
    lv_obj_set_size(face_, LV_HOR_RES, 430);
    lv_obj_set_style_bg_opa(face_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(face_, 0, 0);
    lv_obj_set_style_pad_all(face_, 0, 0);
    lv_obj_remove_flag(face_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(face_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(face_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(face_, 34, 0);
    lv_obj_align(face_, LV_ALIGN_CENTER, 0, -30);
    lv_obj_move_to_index(face_, 1);  // just above the background container

    eyes_row_ = lv_obj_create(face_);
    lv_obj_set_size(eyes_row_, LV_SIZE_CONTENT, 150);
    lv_obj_set_style_bg_opa(eyes_row_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(eyes_row_, 0, 0);
    lv_obj_set_style_pad_all(eyes_row_, 0, 0);
    lv_obj_remove_flag(eyes_row_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_clip_corner(eyes_row_, false, 0);
    lv_obj_add_flag(eyes_row_, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_set_flex_flow(eyes_row_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(eyes_row_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(eyes_row_, 76, 0);
    for (int i = 0; i < 2; i++) {
        eye_[i] = MakeBox(eyes_row_, 96, 136, kNavy, LV_RADIUS_CIRCLE);
        eye_hi_[i] = MakeBox(eye_[i], 24, 24, 0xFFFFFF, LV_RADIUS_CIRCLE);
        lv_obj_set_pos(eye_hi_[i], 20, 20);
        eye_arc_[i] = MakeArc(eyes_row_, 104, 16, 200, 340);
        lv_obj_add_flag(eye_arc_[i], LV_OBJ_FLAG_HIDDEN);
        blush_[i] = MakeBox(eyes_row_, 56, 22, kBlush, LV_RADIUS_CIRCLE);
        lv_obj_add_flag(blush_[i], LV_OBJ_FLAG_FLOATING);
        lv_obj_align(blush_[i], i == 0 ? LV_ALIGN_LEFT_MID : LV_ALIGN_RIGHT_MID, i == 0 ? 6 : -6, 44);
        lv_obj_add_flag(blush_[i], LV_OBJ_FLAG_HIDDEN);
    }

    mouth_box_ = lv_obj_create(face_);
    lv_obj_set_size(mouth_box_, 140, 70);
    lv_obj_set_style_bg_opa(mouth_box_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(mouth_box_, 0, 0);
    lv_obj_set_style_pad_all(mouth_box_, 0, 0);
    lv_obj_remove_flag(mouth_box_, LV_OBJ_FLAG_SCROLLABLE);
    mouth_smile_ = MakeArc(mouth_box_, 64, 10, 20, 160);
    lv_obj_align(mouth_smile_, LV_ALIGN_TOP_MID, 0, -32);
    mouth_big_ = MakeArc(mouth_box_, 120, 12, 15, 165);
    lv_obj_align(mouth_big_, LV_ALIGN_TOP_MID, 0, -66);
    mouth_talk_ = MakeBox(mouth_box_, 60, 42, kNavy, LV_RADIUS_CIRCLE);
    lv_obj_align(mouth_talk_, LV_ALIGN_CENTER, 0, 0);
    mouth_flat_ = MakeBox(mouth_box_, 48, 10, kNavy, 5);
    lv_obj_align(mouth_flat_, LV_ALIGN_CENTER, 0, 0);
    mouth_oh_ = MakeBox(mouth_box_, 28, 28, kNavy, LV_RADIUS_CIRCLE);
    lv_obj_set_style_bg_opa(mouth_oh_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(mouth_oh_, 8, 0);
    lv_obj_set_style_border_color(mouth_oh_, lv_color_hex(kNavy), 0);
    lv_obj_align(mouth_oh_, LV_ALIGN_CENTER, 0, 0);

    bars_row_ = lv_obj_create(face_);
    lv_obj_set_size(bars_row_, LV_SIZE_CONTENT, 44);
    lv_obj_set_style_bg_opa(bars_row_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(bars_row_, 0, 0);
    lv_obj_set_style_pad_all(bars_row_, 0, 0);
    lv_obj_remove_flag(bars_row_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(bars_row_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(bars_row_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(bars_row_, 8, 0);
    for (auto& bar : bar_) {
        bar = MakeBox(bars_row_, 8, 20, kAccent, 4);
    }

    dots_row_ = lv_obj_create(face_);
    lv_obj_set_size(dots_row_, LV_SIZE_CONTENT, 20);
    lv_obj_set_style_bg_opa(dots_row_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(dots_row_, 0, 0);
    lv_obj_set_style_pad_all(dots_row_, 0, 0);
    lv_obj_remove_flag(dots_row_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(dots_row_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(dots_row_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(dots_row_, 12, 0);
    for (auto& dot : dot_) {
        dot = MakeBox(dots_row_, 14, 14, kNavy, LV_RADIUS_CIRCLE);
    }

    for (int i = 0; i < 2; i++) {
        zz_[i] = lv_label_create(face_);
        lv_label_set_text(zz_[i], i == 0 ? "Z" : "z");
        lv_obj_set_style_text_color(zz_[i], lv_color_hex(0x6B7D90), 0);
        lv_obj_add_flag(zz_[i], LV_OBJ_FLAG_FLOATING);
        lv_obj_align(zz_[i], LV_ALIGN_TOP_RIGHT, i == 0 ? -70 : -110, i == 0 ? 30 : 70);
    }

    // ---- Status chip (reuses the shared status/notification labels) -------
    chip_ = lv_obj_create(screen);
    lv_obj_set_size(chip_, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_style_radius(chip_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(chip_, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(chip_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(chip_, 1, 0);
    lv_obj_set_style_border_color(chip_, lv_color_hex(kCardBorder), 0);
    lv_obj_set_style_pad_hor(chip_, 18, 0);
    lv_obj_set_style_pad_ver(chip_, 6, 0);
    lv_obj_remove_flag(chip_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(chip_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(chip_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(chip_, 10, 0);
    lv_obj_align(chip_, LV_ALIGN_TOP_MID, 0, 58);
    chip_dot_ = MakeBox(chip_, 12, 12, kGreen, LV_RADIUS_CIRCLE);
    lv_obj_set_parent(status_label_, chip_);
    lv_obj_set_parent(notification_label_, chip_);
    lv_obj_set_width(status_label_, LV_SIZE_CONTENT);
    lv_obj_set_style_max_width(status_label_, 360, 0);
    lv_obj_set_width(notification_label_, LV_SIZE_CONTENT);
    lv_obj_set_style_max_width(notification_label_, 360, 0);
    lv_obj_add_flag(status_bar_, LV_OBJ_FLAG_HIDDEN);

    // ---- Robot name, centred in the top bar --------------------------------
    name_label_ = lv_label_create(top_bar_);
    lv_obj_move_to_index(name_label_, 1);  // between the network icon and the right icons
    {
        Settings robot("robot", false);
        robot_name_ = robot.GetString("name", ROBOT_DEFAULT_NAME);
    }
    lv_label_set_text(name_label_, robot_name_.c_str());

    // ---- Speaker line inside the subtitle card -----------------------------
    speaker_label_ = lv_label_create(bottom_bar_);
    lv_obj_move_to_index(speaker_label_, 0);
    lv_obj_set_style_transform_scale(speaker_label_, 150, 0);  // ~60% of the 30 px font
    lv_obj_set_style_transform_pivot_x(speaker_label_, 0, 0);
    lv_obj_set_style_transform_pivot_y(speaker_label_, 0, 0);
    lv_obj_set_style_margin_bottom(speaker_label_, -12, 0);
    lv_obj_set_style_text_letter_space(speaker_label_, 1, 0);
    lv_label_set_text(speaker_label_, "");

    // ---- Clock in the top bar --------------------------------------------
    lv_obj_t* right_icons = lv_obj_get_parent(battery_label_);
    clock_label_ = lv_label_create(right_icons);
    lv_label_set_text(clock_label_, "");
    lv_obj_set_style_margin_left(clock_label_, 10, 0);

    // ---- Camera notice at the very bottom (scaled-down text) --------------
    notice_label_ = lv_label_create(screen);
    lv_label_set_text(notice_label_, "Có camera nhận diện · chỉ lưu khi bạn đồng ý");
    // Laid out 700 px wide (one line at 30 px), drawn at ~65% around its centre.
    // The screen is not scrollable, so the wider box does not make it scroll.
    lv_obj_set_width(notice_label_, 700);
    lv_obj_set_style_text_align(notice_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_transform_scale(notice_label_, 166, 0);
    lv_obj_set_style_transform_pivot_x(notice_label_, 350, 0);
    lv_obj_set_style_transform_pivot_y(notice_label_, 15, 0);
    lv_obj_align(notice_label_, LV_ALIGN_BOTTOM_MID, 0, -6);

    // The stock emoji widget only shows images from an emoji pack (see Tick()).
    lv_obj_add_flag(emoji_label_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(emoji_image_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_align(emoji_box_, LV_ALIGN_CENTER, 0, -30);
    lv_obj_add_flag(emoji_box_, LV_OBJ_FLAG_HIDDEN);

    // ---- Live log view (replaces the face while on) --------------------------
    log_capture::Install();
    log_panel_ = lv_obj_create(screen);
    lv_obj_set_size(log_panel_, LV_HOR_RES, LV_VER_RES - 56);
    lv_obj_align(log_panel_, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_radius(log_panel_, 0, 0);
    lv_obj_set_style_border_width(log_panel_, 0, 0);
    lv_obj_set_style_bg_color(log_panel_, lv_color_hex(0x0E1420), 0);
    lv_obj_set_style_bg_opa(log_panel_, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(log_panel_, 8, 0);
    lv_obj_remove_flag(log_panel_, LV_OBJ_FLAG_SCROLLABLE);
    log_label_ = lv_label_create(log_panel_);
    lv_obj_set_width(log_label_, lv_pct(100));
    lv_label_set_long_mode(log_label_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_font(log_label_, &font_bvp_16_4, 0);
    lv_obj_set_style_text_color(log_label_, lv_color_hex(0x9BE7A0), 0);
    lv_obj_align(log_label_, LV_ALIGN_BOTTOM_LEFT, 0, 0);  // newest line at the bottom
    lv_label_set_text(log_label_, "(waiting for logs...)");
    lv_obj_add_flag(log_panel_, LV_OBJ_FLAG_HIDDEN);
    {
        Settings robot("robot", false);
        show_logs_ = robot.GetInt("show_logs", 0) != 0;
    }

    {
        Settings robot("robot", false);
        local_orient_ = robot.GetInt("orientation", 0);
        local_home_ = robot.GetInt("home", 1);   // phone-like home screen by default
    }
    // ---- Profile-driven extras: idle info, quick buttons, QR card, sleep ------
    extras_.Setup({screen, face_, emoji_box_, bottom_bar_, notice_label_});

    // ---- Settings: hold the top bar for 3 s ---------------------------------
    SettingsPanel::Callbacks toggles{
        .get_show_logs = [this]() { return show_logs_.load(); },
        .set_show_logs = [this](bool on) { SetShowLogs(on); },
        .reset_wifi = [this]() { if (wifi_reset_) wifi_reset_(); },
        .get_dark = [this]() { return current_theme_ != nullptr && current_theme_->name() == "dark"; },
        .set_dark = [this](bool on) { if (theme_switch_) theme_switch_(on); },
        .get_home = [this]() { return HomeEnabled(); },
        .set_home = [this](bool on) {
            local_home_ = on ? 1 : 0;
            Settings robot("robot", true);
            robot.SetInt("home", on ? 1 : 0);
        },
        .get_landscape = [this]() { return landscape_.load(); },
        .set_landscape = [this](bool on) {
            local_orient_ = on ? 1 : 0;
            Settings robot("robot", true);
            robot.SetInt("orientation", on ? 1 : 0);
        },
    };
    settings_ = std::make_unique<SettingsPanel>(toggles);
    // ---- Phone-like home screen (off unless the profile or the settings switch turns it on)
    {
        auto theme = static_cast<LvglTheme*>(current_theme_);
        const lv_font_t* icons = nullptr;
        if (theme != nullptr) {
            if (theme->large_icon_font()) icons = theme->large_icon_font()->font();
            else if (theme->icon_font()) icons = theme->icon_font()->font();
        }
        home_.Setup(screen, icons, HomeScreen::Callbacks{
            .open_settings = [this]() {
                if (settings_ && !settings_->IsOpen())
                    settings_->Open(lv_obj_get_style_text_font(lv_screen_active(), LV_PART_MAIN));
            },
            .timer_done = [this]() {
                if (locked_.load()) ApplyLock(false);
                phone_.Post("timer", "Hết giờ hẹn", "Đã đếm ngược xong", false);
            },
            .notifications = [this]() {
                std::vector<HomeScreen::Note> out;
                for (auto& n : phone_.Recent(3)) out.push_back({n.first, n.second});
                return out;
            },
        });
        // ---- Phone chrome: status bar (pull down for the quick panel), swipe up to go home
        const lv_font_t* small_icons = icons;
        if (theme != nullptr && theme->icon_font()) small_icons = theme->icon_font()->font();
        phone_.Setup(lv_obj_get_style_text_font(screen, LV_PART_MAIN), small_icons, PhoneUi::Callbacks{
            .toggles = toggles,
            .open_settings = [this]() {
                if (settings_ && !settings_->IsOpen())
                    settings_->Open(lv_obj_get_style_text_font(lv_screen_active(), LV_PART_MAIN));
            },
            .swipe_home = [this]() {
                auto state = Application::GetInstance().GetDeviceState();
                if (state == kDeviceStateListening || state == kDeviceStateSpeaking) {
                    end_chat_ms_ = lv_tick_get() | 1;
                    end_chat_aborted_ = false;
                }
                home_.GoHome();
            },
            .show_home_bar = [this]() { return home_.InApp(); },
            .status_color = [this]() -> uint32_t {
                uint32_t c = home_.StatusColor();
                if (c != 0) return c;
                return static_cast<const Palette*>(PaletteFor())->ink;
            },
            .lock = [this]() { ApplyLock(true); },
            .reboot = []() {
                auto& app = Application::GetInstance();
                app.Schedule([&app]() { app.Reboot(); });
            },
            .open_timer = [this]() { home_.OpenTimer(); },
            .mic_changed = [this]() { mic_end_sent_ = false; },
            .camera_active = [this]() {
                return !QuickState::Get().camera_off.load() && AssistantOpen() && !landscape_.load();
            },
            .check_update = []() { UpdateChecker::Instance().CheckNow(); },
        });
    }
    // The touch hook is attached in TickPanels() (the touch input may register later).

    // Boot straight into the lock screen: the first panel tick can come seconds later
    // while the rest of the system starts, and the face would show until then.
    if (HomeEnabled()) home_.StartLocked();

    ApplyStyle();
    ApplyLook(ComputeLook());
    timer_ = lv_timer_create(TimerCb, 33, this);
}

void RobotFaceDisplay::SetShowLogs(bool on) {
    show_logs_ = on;
    Settings robot("robot", true);
    robot.SetInt("show_logs", on ? 1 : 0);
    // TickPanels() shows or hides the view on the LVGL task.
}

void RobotFaceDisplay::OpenSettings() {
    DisplayLockGuard lock(this);
    if (settings_ && !settings_->IsOpen()) {
        ESP_LOGI("RobotFace", "opening the settings panel");
        settings_->Open(lv_obj_get_style_text_font(lv_screen_active(), LV_PART_MAIN));
    }
}

// Input-device events fire for every touch, whatever object is under the finger.
// Holding the top 160 px of the screen for 3 s opens the settings.
void RobotFaceDisplay::TouchEvent(lv_event_t* e) {
    auto* self = static_cast<RobotFaceDisplay*>(lv_event_get_user_data(e));
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t* indev = lv_indev_active();
    lv_point_t p = {0, 0};
    if (indev != nullptr) lv_indev_get_point(indev, &p);
    if (self->locked_.load()) return;   // screen off: touches do nothing
    if (code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING || code == LV_EVENT_RELEASED ||
        code == LV_EVENT_PRESS_LOST) {
        bool covered = (self->settings_ && self->settings_->IsOpen()) || self->phone_.shade_open() ||
                       kiosk::PadOpen();
        self->home_.apps().OnTouch(code, p, covered);   // pull to refresh in the apps
    }
    if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        // The settings panel covers the gesture zones: swipe up from the bottom edge or
        // right from the left edge closes it, like an app.
        int32_t gx = p.x - self->press_pt_.x, gy = p.y - self->press_pt_.y;
        bool from_bottom = self->press_pt_.y > (int32_t)LV_VER_RES - 60 && gy < -50;
        bool from_left = self->press_pt_.x < 30 && gx > 50;
        if (self->settings_ && self->settings_->IsOpen() && (from_bottom || from_left)) {
            ESP_LOGI("RobotFace", "swipe: close the settings");
            self->settings_->Close();
            return;
        }
    }
    if (code == LV_EVENT_RELEASED) {
        // "Chạm để nói": a short tap on the face (not on a button, not on a panel)
        int32_t dx = p.x - self->press_pt_.x, dy = p.y - self->press_pt_.y;
        lv_obj_t* target = indev ? lv_indev_get_active_obj() : nullptr;
        bool on_face = target == nullptr || (lv_obj_get_screen(target) == lv_screen_active() &&
                                             !lv_obj_has_class(target, &lv_button_class));
        if (!self->press_fired_ && on_face && lv_tick_elaps(self->press_start_ms_) < 700 &&
            dx * dx + dy * dy < 30 * 30) {
            self->OnFaceTap();
        }
    }
    if (code == LV_EVENT_PRESSED) {
        self->press_start_ms_ = lv_tick_get();
        self->press_pt_ = p;
        self->press_fired_ = false;
        ESP_LOGI("RobotFace", "touch at %d,%d", (int)p.x, (int)p.y);
    }
}

void RobotFaceDisplay::TickPanels() {
    if (!touch_hooked_) {
        for (lv_indev_t* in = lv_indev_get_next(nullptr); in != nullptr; in = lv_indev_get_next(in)) {
            if (lv_indev_get_type(in) == LV_INDEV_TYPE_POINTER) {
                lv_indev_add_event_cb(in, TouchEvent, LV_EVENT_ALL, this);
                touch_hooked_ = true;
                touch_indev_ = in;
                ESP_LOGI("RobotFace", "touch hooked for the settings gesture");
            }
        }
    }
    if (settings_) settings_->Tick();
    {
        int profile_orient = RobotProfileStore::Instance().orientation();
        int want = profile_orient >= 0 ? profile_orient : local_orient_.load();
        if (want != applied_orient_) ApplyOrientation(want);
    }
    {
        const Palette& pal = *static_cast<const Palette*>(PaletteFor());
        auto state = Application::GetInstance().GetDeviceState();
        bool idle = state == kDeviceStateIdle;
        // An over-the-air update shows its progress on the face (subtitle): bring it up.
        bool upgrading = state == kDeviceStateUpgrading;
        bool talking = state == kDeviceStateListening || state == kDeviceStateSpeaking || upgrading;
        if (upgrading) {
            bool first = upgrade_cover_ == nullptr;
            if (first) {
                if (locked_.load()) {
                    if (lock_cover_ != nullptr) {
                        lv_obj_delete(lock_cover_);
                        lock_cover_ = nullptr;
                    }
                    locked_ = false;
                    if (auto* bl = Board::GetInstance().GetBacklight()) bl->RestoreBrightness();
                }
                phone_.CloseShade(false);
                phone_.HidePowerMenu();
                if (settings_ && settings_->IsOpen()) settings_->Close();
            }
            ShowUpgradeCover();
            // Flash writes stall the PSRAM frame buffer: anything that still redraws (live
            // tiles, the status bar, a notification banner, an animation under the cover)
            // makes the screen flicker. Nothing but the cover is ticked until the reboot.
            return;
        } else if (upgrade_cover_ != nullptr) {   // the update failed: back to normal
            lv_obj_delete(upgrade_cover_);
            upgrade_cover_ = upgrade_label_ = upgrade_bar_ = nullptr;
            upgrade_percent_ = 0;
            for (lv_obj_t* o : upgrade_hidden_) {
                if (lv_obj_is_valid(o)) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
            }
            upgrade_hidden_.clear();
            if (auto* bl = Board::GetInstance().GetBacklight()) bl->RestoreBrightness();
        }
        home_.Tick(HomeEnabled(), !talking, pal.glow);
        extras_.Tick(idle && !home_.covering(), pal.glow);
    }
    {
        int req = lock_req_.exchange(-1);
        if (req >= 0 && (req == 1) != locked_.load()) ApplyLock(req == 1);
        if (power_req_.exchange(false)) {
            if (locked_.load()) ApplyLock(false);
            phone_.ShowPowerMenu();
        }
    }
    phone_.Tick();
    if (end_chat_req_.exchange(false)) {
        auto state = Application::GetInstance().GetDeviceState();
        if (state == kDeviceStateListening || state == kDeviceStateSpeaking || state == kDeviceStateConnecting) {
            end_chat_ms_ = lv_tick_get() | 1;
            end_chat_aborted_ = false;
        }
    }
    TickEndChat();
    TickQuick();
    bool want = show_logs_.load();
    if (want != logs_visible_) {
        logs_visible_ = want;
        log_capture::SetEnabled(want);
        if (want) {
            lv_obj_remove_flag(log_panel_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(log_panel_);
            log_seq_shown_ = log_capture::Sequence() - 1;  // force a refresh
        } else {
            lv_obj_add_flag(log_panel_, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (logs_visible_) {
        uint32_t seq = log_capture::Sequence();
        if (seq != log_seq_shown_) {
            log_seq_shown_ = seq;
            std::string text = log_capture::Snapshot(48);
            lv_label_set_text(log_label_, text.empty() ? "(waiting for logs...)" : text.c_str());
        }
    }
}

void RobotFaceDisplay::ApplyOrientation(int orient) {
    lv_display_t* disp = lv_display_get_default();
    if (disp == nullptr) return;
    lv_display_rotation_t rot = orient == 1 ? LV_DISPLAY_ROTATION_90
                                : orient == 2 ? LV_DISPLAY_ROTATION_270 : LV_DISPLAY_ROTATION_0;
    lv_display_set_rotation(disp, rot);
    applied_orient_ = orient;
    landscape_ = orient != 0;
    ESP_LOGI("RobotFace", "orientation %d (%dx%d)", orient, (int)LV_HOR_RES, (int)LV_VER_RES);
    if (settings_ && settings_->IsOpen()) settings_->Close();
    Relayout();
    phone_.Relayout();
    if (lock_cover_ != nullptr) lv_obj_set_size(lock_cover_, LV_HOR_RES, LV_VER_RES);
}

void RobotFaceDisplay::ApplyLock(bool on) {
    auto* backlight = Board::GetInstance().GetBacklight();
    if (on) {
        ESP_LOGI("RobotFace", "screen off (power button)");
        kiosk::Relock();
        phone_.CloseShade(false);
        phone_.HidePowerMenu();
        if (settings_ && settings_->IsOpen()) settings_->Close();
        home_.ShowLock();
        auto state = Application::GetInstance().GetDeviceState();
        if (state == kDeviceStateListening || state == kDeviceStateSpeaking) {
            end_chat_ms_ = lv_tick_get() | 1;
            end_chat_aborted_ = false;
        }
        if (lock_cover_ == nullptr) {
            lock_cover_ = lv_obj_create(lv_layer_sys());
            lv_obj_set_style_bg_color(lock_cover_, lv_color_black(), 0);
            lv_obj_set_style_bg_opa(lock_cover_, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(lock_cover_, 0, 0);
            lv_obj_set_style_radius(lock_cover_, 0, 0);
            lv_obj_remove_flag(lock_cover_, LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_add_flag(lock_cover_, LV_OBJ_FLAG_CLICKABLE);
            // off by the clinic-hours schedule: a touch wakes the screen (next tick)
            lv_obj_add_event_cb(lock_cover_, [](lv_event_t* e) {
                auto* self = static_cast<RobotFaceDisplay*>(lv_event_get_user_data(e));
                if (self->sched_off_.load()) self->lock_req_ = 0;
            }, LV_EVENT_CLICKED, this);
        }
        lv_obj_set_size(lock_cover_, LV_HOR_RES, LV_VER_RES);
        lv_obj_set_pos(lock_cover_, 0, 0);
        locked_ = true;
        if (backlight) backlight->SetBrightness(0, false);
    } else {
        ESP_LOGI("RobotFace", "screen on (power button)");
        if (lock_cover_ != nullptr) {
            lv_obj_delete(lock_cover_);
            lock_cover_ = nullptr;
        }
        locked_ = false;
        awake_ms_ = lv_tick_get();
        home_.ShowLock();
        if (backlight) backlight->RestoreBrightness();
    }
}

// Quick settings that act over time: "Tắt mic" ends a running chat, "Tự tắt màn" turns
// the screen off after a while without touches (not in the assistant or the photo frame).
// The phone shell is always on: the robot face is the assistant app, not a look.
bool RobotFaceDisplay::HomeEnabled() {
    return true;
}

void RobotFaceDisplay::OnFaceTap() {
    auto& q = QuickState::Get();
    if (!q.ptt.load() || q.mic_off.load() || !AssistantOpen() || phone_.shade_open()) return;
    auto& app = Application::GetInstance();
    auto state = app.GetDeviceState();
    if (state == kDeviceStateListening) {
        ESP_LOGI("RobotFace", "tap to talk: send");
        app.StopListening();
    } else if (state == kDeviceStateIdle || state == kDeviceStateSpeaking) {
        ESP_LOGI("RobotFace", "tap to talk: listen");
        app.StartListening();   // manual stop: the robot waits for the next tap
    }
}

void RobotFaceDisplay::ShowUpgradeCover() {
    if (upgrade_cover_ == nullptr) {
        ESP_LOGI("RobotFace", "firmware update: still screen");
        lv_obj_t* c = lv_obj_create(lv_layer_sys());
        lv_obj_set_size(c, LV_HOR_RES, LV_VER_RES);
        lv_obj_set_pos(c, 0, 0);
        lv_obj_set_style_bg_color(c, lv_color_hex(0x05070C), 0);
        lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(c, 0, 0);
        lv_obj_set_style_radius(c, 0, 0);
        lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);   // nothing to tap during the update
        lv_obj_set_style_text_font(c, lv_obj_get_style_text_font(lv_screen_active(), LV_PART_MAIN), 0);
        lv_obj_t* title = lv_label_create(c);
        lv_obj_set_style_text_color(title, lv_color_hex(0xE8EEF6), 0);
        lv_label_set_text(title, "Đang cập nhật phần mềm");
        lv_obj_align(title, LV_ALIGN_CENTER, 0, -70);
        upgrade_label_ = lv_label_create(c);
        lv_obj_set_style_text_color(upgrade_label_, lv_color_hex(0x5EEAD4), 0);
        lv_label_set_text(upgrade_label_, "0%");
        lv_obj_align(upgrade_label_, LV_ALIGN_CENTER, 0, 0);
        upgrade_bar_ = lv_bar_create(c);
        lv_obj_set_size(upgrade_bar_, LV_HOR_RES - 120, 14);
        lv_bar_set_range(upgrade_bar_, 0, 100);
        lv_obj_set_style_bg_color(upgrade_bar_, lv_color_hex(0x1F2A3C), LV_PART_MAIN);
        lv_obj_set_style_bg_color(upgrade_bar_, lv_color_hex(0x5EEAD4), LV_PART_INDICATOR);
        lv_obj_set_style_anim_duration(upgrade_bar_, 0, 0);
        lv_obj_align(upgrade_bar_, LV_ALIGN_CENTER, 0, 50);
        lv_obj_t* note = lv_label_create(c);
        lv_obj_set_style_text_color(note, lv_color_hex(0x9AA8BA), 0);
        lv_label_set_text(note, "Đừng tắt nguồn. Robot sẽ tự khởi động lại.");
        lv_obj_set_width(note, LV_HOR_RES - 60);
        lv_label_set_long_mode(note, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_align(note, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(note, LV_ALIGN_CENTER, 0, 120);
        upgrade_cover_ = c;
        upgrade_shown_ = -1;
        // Hide everything under the cover, so no animation or clock there asks for a redraw.
        upgrade_hidden_.clear();
        for (lv_obj_t* parent : {lv_screen_active(), lv_layer_top()}) {
            uint32_t n = lv_obj_get_child_count(parent);
            for (uint32_t i = 0; i < n; i++) {
                lv_obj_t* o = lv_obj_get_child(parent, i);
                if (!lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) {
                    lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
                    upgrade_hidden_.push_back(o);
                }
            }
        }
        lv_anim_delete_all();   // nothing left to animate
        // The panel still blinks on every flash erase: the DSI frame DMA is restarted by an
        // interrupt that cannot run while the cache is off (CONFIG_LCD_DSI_ISR_CACHE_SAFE is
        // not usable here: the LVGL port and camera callbacks are not in IRAM). Keep the
        // screen dim during the update so the blinking is barely visible.
        if (auto* bl = Board::GetInstance().GetBacklight()) bl->SetBrightness(12, false);
    }
    int pct = upgrade_percent_.load();
    if (pct != upgrade_shown_) {
        upgrade_shown_ = pct;
        lv_label_set_text_fmt(upgrade_label_, "%d%%", pct < 0 ? 0 : pct);
        lv_bar_set_value(upgrade_bar_, pct < 0 ? 0 : pct, LV_ANIM_OFF);
    }
}

void RobotFaceDisplay::TickQuick() {
    auto& q = QuickState::Get();
    auto state = Application::GetInstance().GetDeviceState();
    {
        std::string hint;
        if (q.ptt.load() && !q.mic_off.load() && AssistantOpen()) {
            if (state == kDeviceStateListening) hint = "Đang nghe... chạm để gửi";
            else if (state == kDeviceStateSpeaking) hint = "Chạm để ngắt và nói";
            else if (state == kDeviceStateIdle) hint = "Chạm vào màn hình để nói";
        }
        if (hint != ptt_text_) {
            ptt_text_ = hint;
            if (ptt_hint_ == nullptr && !hint.empty()) {
                ptt_hint_ = lv_label_create(lv_screen_active());
                lv_obj_set_style_bg_opa(ptt_hint_, LV_OPA_COVER, 0);
                lv_obj_set_style_radius(ptt_hint_, 20, 0);
                lv_obj_set_style_pad_hor(ptt_hint_, 18, 0);
                lv_obj_set_style_pad_ver(ptt_hint_, 6, 0);
            }
            if (ptt_hint_ != nullptr) {
                if (hint.empty()) {
                    lv_obj_add_flag(ptt_hint_, LV_OBJ_FLAG_HIDDEN);
                } else {
                    const Palette& pal = *static_cast<const Palette*>(PaletteFor());
                    bool listening = state == kDeviceStateListening;
                    lv_obj_set_style_bg_color(ptt_hint_, lv_color_hex(listening ? pal.ink : pal.card), 0);
                    lv_obj_set_style_text_color(ptt_hint_, lv_color_hex(listening ? pal.bg : pal.ink), 0);
                    lv_label_set_text(ptt_hint_, hint.c_str());
                    lv_obj_align(ptt_hint_, LV_ALIGN_TOP_MID, 0, landscape_.load() ? 110 : 120);
                    lv_obj_remove_flag(ptt_hint_, LV_OBJ_FLAG_HIDDEN);
                    lv_obj_move_foreground(ptt_hint_);
                }
            }
        }
    }
    if (q.mic_off.load() && (state == kDeviceStateListening || state == kDeviceStateSpeaking)) {
        if (!mic_end_sent_) {
            mic_end_sent_ = true;
            end_chat_ms_ = lv_tick_get() | 1;
            end_chat_aborted_ = false;
        }
    } else if (state == kDeviceStateIdle) {
        mic_end_sent_ = false;
    }
    // A noisy room or music keeps the voice detector "on" and the robot would listen
    // forever: one turn of listening lasts at most LISTEN_MAX_MS, then what was heard is
    // sent (manual stop). Not with "Chạm để nói" (the visitor taps to send).
    if (state == kDeviceStateListening && !q.ptt.load()) {
        if (listen_start_ms_ == 0) listen_start_ms_ = lv_tick_get() | 1;
        if (lv_tick_elaps(listen_start_ms_) > LISTEN_MAX_MS && !listen_capped_) {
            listen_capped_ = true;
            ESP_LOGI("RobotFace", "listening for %d s: sending what was heard", LISTEN_MAX_MS / 1000);
            auto& app = Application::GetInstance();
            app.Schedule([&app]() {
                if (app.GetDeviceState() == kDeviceStateListening) app.StopListening();
            });
        }
    } else {
        listen_start_ms_ = 0;
        listen_capped_ = false;
    }

    int minutes = QuickState::AutolockMinutes(q.autolock.load());
    if (minutes > 0 && !locked_.load() && state == kDeviceStateIdle && home_.covering() &&
        !home_.InFrame() && !phone_.shade_open() &&
        lv_display_get_inactive_time(nullptr) > (uint32_t)minutes * 60000 &&
        lv_tick_elaps(awake_ms_) > (uint32_t)minutes * 60000) {
        ESP_LOGI("RobotFace", "auto screen off after %d min", minutes);
        ApplyLock(true);
    }

    // Clinic hours (admin profile "sleep": {"from","to"}): outside them the screen goes off
    // after a minute without touches; a touch wakes it for a minute, and it comes back on
    // by itself at opening time.
    if (InSleepWindow()) {
        if (!locked_.load() && state == kDeviceStateIdle && !phone_.shade_open() && !kiosk::PadOpen() &&
            lv_display_get_inactive_time(nullptr) > 60000 && lv_tick_elaps(awake_ms_) > 60000) {
            ESP_LOGI("RobotFace", "outside clinic hours: screen off");
            ApplyLock(true);
            sched_off_ = true;
        }
    } else if (sched_off_.load()) {
        sched_off_ = false;
        if (locked_.load()) {
            ESP_LOGI("RobotFace", "clinic hours: screen on");
            ApplyLock(false);
        }
    }
}

bool RobotFaceDisplay::InSleepWindow() const {
    RobotProfile p = RobotProfileStore::Instance().Get();
    if (p.sleep_from < 0) return false;
    time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    if (t.tm_year + 1900 < 2025) return false;   // clock not set from the server yet
    int m = t.tm_hour * 60 + t.tm_min;
    return p.sleep_from < p.sleep_to ? (m >= p.sleep_from && m < p.sleep_to)
                                     : (m >= p.sleep_from || m < p.sleep_to);
}

void RobotFaceDisplay::TickEndChat() {
    if (end_chat_ms_ == 0) return;
    if (lv_tick_elaps(end_chat_ms_) > 6000) {
        end_chat_ms_ = 0;
        return;
    }
    auto& app = Application::GetInstance();
    auto state = app.GetDeviceState();
    if (state == kDeviceStateSpeaking) {
        if (!end_chat_aborted_) {
            end_chat_aborted_ = true;
            app.Schedule([&app]() {
                if (app.GetDeviceState() == kDeviceStateSpeaking) app.AbortSpeaking(kAbortReasonNone);
            });
        }
    } else if (state == kDeviceStateListening) {
        end_chat_ms_ = 0;
        // re-check on the main task: toggling from idle would start a new chat
        app.Schedule([&app]() {
            if (app.GetDeviceState() == kDeviceStateListening) app.ToggleChatState();
        });
    } else if (state == kDeviceStateIdle) {
        end_chat_ms_ = 0;
    }
}

void RobotFaceDisplay::Relayout() {
    bool land = landscape_;
    if (container_) lv_obj_set_size(container_, LV_HOR_RES, LV_VER_RES);
    if (top_bar_) lv_obj_set_width(top_bar_, LV_HOR_RES);
    if (status_bar_) lv_obj_set_width(status_bar_, LV_HOR_RES);
    if (face_) {
        if (land) {
            lv_obj_set_size(face_, 440, 400);
            lv_obj_align(face_, LV_ALIGN_LEFT_MID, 10, 16);
        } else {
            lv_obj_set_size(face_, LV_HOR_RES, 430);
            lv_obj_align(face_, LV_ALIGN_CENTER, 0, -30);
        }
    }
    if (emoji_box_) {
        if (land) lv_obj_align(emoji_box_, LV_ALIGN_LEFT_MID, 50, 16);
        else lv_obj_align(emoji_box_, LV_ALIGN_CENTER, 0, -30);
    }
    if (chip_) {
        if (land) lv_obj_align(chip_, LV_ALIGN_TOP_RIGHT, -20, 58);
        else lv_obj_align(chip_, LV_ALIGN_TOP_MID, 0, 58);
    }
    if (notice_label_) lv_obj_align(notice_label_, LV_ALIGN_BOTTOM_MID, 0, -6);
    if (log_panel_) {
        lv_obj_set_size(log_panel_, LV_HOR_RES, LV_VER_RES - 56);
        lv_obj_align(log_panel_, LV_ALIGN_BOTTOM_MID, 0, 0);
    }
    ApplyStyle();
    extras_.SetLandscape(land);
    home_.SetLandscape(land);
    look_applied_ = false;
}

const void* RobotFaceDisplay::PaletteFor() const {
    bool dark = current_theme_ != nullptr && current_theme_->name() == "dark";
    return dark ? &kDarkPalette : &kLightPalette;
}

void RobotFaceDisplay::ApplyStyle() {
    const Palette& pal = *static_cast<const Palette*>(PaletteFor());
    lv_obj_t* screen = lv_screen_active();
    lv_color_t navy = lv_color_hex(pal.ink);
    lv_color_t text = lv_color_hex(pal.glow ? 0xE8EEF6 : pal.ink);
    // face parts
    auto paint = [&](lv_obj_t* o) {
        if (o == nullptr) return;
        lv_obj_set_style_bg_color(o, navy, 0);
        lv_obj_set_style_shadow_width(o, pal.glow ? 28 : 0, 0);
        lv_obj_set_style_shadow_color(o, navy, 0);
        lv_obj_set_style_shadow_opa(o, pal.glow ? LV_OPA_50 : LV_OPA_TRANSP, 0);
    };
    for (int i = 0; i < 2; i++) {
        paint(eye_[i]);
        if (eye_arc_[i]) lv_obj_set_style_arc_color(eye_arc_[i], navy, LV_PART_MAIN);
        if (eye_hi_[i]) lv_obj_set_style_bg_opa(eye_hi_[i], pal.glow ? LV_OPA_70 : LV_OPA_COVER, 0);
    }
    paint(mouth_talk_);
    paint(mouth_flat_);
    for (auto d : dot_) paint(d);
    for (lv_obj_t* a : {mouth_smile_, mouth_big_}) if (a) lv_obj_set_style_arc_color(a, navy, LV_PART_MAIN);
    if (mouth_oh_) lv_obj_set_style_border_color(mouth_oh_, navy, 0);
    if (chip_) {
        lv_obj_set_style_bg_color(chip_, lv_color_hex(pal.card), 0);
        lv_obj_set_style_border_color(chip_, lv_color_hex(pal.card_border), 0);
    }
    // labels inherit the theme font (Be Vietnam Pro) set on the screen by LcdDisplay
    lv_obj_set_style_text_color(screen, text, 0);
    lv_obj_set_style_bg_color(screen, lv_color_hex(pal.bg), 0);
    if (container_) lv_obj_set_style_bg_color(container_, lv_color_hex(pal.bg), 0);
    if (top_bar_) {
        lv_obj_set_style_bg_opa(top_bar_, LV_OPA_TRANSP, 0);
        // The phone status bar (phone_ui.h) shows the time and Wi-Fi on every screen and
        // the status chip shows the robot's name: the stock top bar would draw over it.
        lv_obj_add_flag(top_bar_, LV_OBJ_FLAG_HIDDEN);
    }
    for (lv_obj_t* l : {network_label_, name_label_, mute_label_, battery_label_, clock_label_, status_label_,
                        notification_label_, chat_message_label_}) {
        if (l) lv_obj_set_style_text_color(l, text, 0);
    }
    if (notice_label_) lv_obj_set_style_text_color(notice_label_, lv_color_hex(pal.muted), 0);
    if (bottom_bar_) {
        lv_obj_set_width(bottom_bar_, landscape_ ? 330 : LV_HOR_RES - 40);
        lv_obj_set_height(bottom_bar_, LV_SIZE_CONTENT);
        lv_obj_set_style_max_height(bottom_bar_, 260, 0);
        lv_obj_set_style_bg_color(bottom_bar_, lv_color_hex(pal.card), 0);
        lv_obj_set_style_bg_opa(bottom_bar_, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(bottom_bar_, 1, 0);
        lv_obj_set_style_border_color(bottom_bar_, lv_color_hex(pal.card_border), 0);
        lv_obj_set_style_radius(bottom_bar_, 20, 0);
        lv_obj_set_style_pad_hor(bottom_bar_, 20, 0);
        lv_obj_set_style_pad_ver(bottom_bar_, 14, 0);
        if (landscape_) lv_obj_align(bottom_bar_, LV_ALIGN_RIGHT_MID, -20, 30);
        else lv_obj_align(bottom_bar_, LV_ALIGN_BOTTOM_MID, 0, -54);
    }
    if (bottom_bar_) {
        lv_obj_set_flex_flow(bottom_bar_, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(bottom_bar_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_set_style_pad_row(bottom_bar_, 2, 0);
    }
    if (speaker_label_) {
        lv_obj_set_style_text_color(speaker_label_, lv_color_hex(pal.glow ? pal.ink : kAccent), 0);
    }
    if (chat_message_label_) {
        lv_obj_set_width(chat_message_label_, landscape_ ? 288 : LV_HOR_RES - 82);
        lv_label_set_long_mode(chat_message_label_, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_align(chat_message_label_, LV_TEXT_ALIGN_LEFT, 0);
    }
}

RobotFaceDisplay::Look RobotFaceDisplay::ComputeLook() const {
    auto state = Application::GetInstance().GetDeviceState();
    Feeling f = Classify(emotion_);
    Look l;
    switch (state) {
        case kDeviceStateListening:
            l.eyes = Eyes::kWide;
            l.mouth = Mouth::kFlat;
            l.bars = true;
            l.dot_color = kAccent;
            break;
        case kDeviceStateConnecting:
            l.eyes = Eyes::kThinking;
            l.mouth = Mouth::kOh;
            l.dots = true;
            l.dot_color = kAmber;
            break;
        case kDeviceStateSpeaking:
            l.mouth = Mouth::kTalk;
            l.dot_color = kAccent;
            // the face follows the feeling of the answer (emotion from the server)
            l.eyes = f == Feeling::kHappy       ? Eyes::kHappy
                     : f == Feeling::kConfused  ? Eyes::kConfused
                     : f == Feeling::kThinking  ? Eyes::kThinking
                     : f == Feeling::kSad       ? Eyes::kSad
                     : f == Feeling::kSurprised ? Eyes::kWide
                                                : Eyes::kOpen;
            l.blush = f == Feeling::kHappy;
            break;
        case kDeviceStateFatalError:
            l.eyes = Eyes::kConfused;
            l.mouth = Mouth::kFlat;
            l.dot_color = kRed;
            break;
        default:
            if (f == Feeling::kSleepy) {
                l.eyes = Eyes::kClosed;
                l.mouth = Mouth::kSleep;
                l.zz = true;
                l.dot_color = kGrey;
            } else if (f == Feeling::kHappy) {
                l.eyes = Eyes::kHappy;
                l.mouth = Mouth::kBigSmile;
                l.blush = true;
            } else if (f == Feeling::kConfused) {
                l.eyes = Eyes::kConfused;
                l.mouth = Mouth::kFlat;
                l.dot_color = kAmber;
            } else if (f == Feeling::kSad) {
                l.eyes = Eyes::kSad;
                l.mouth = Mouth::kFlat;
            } else if (f == Feeling::kSurprised) {
                l.eyes = Eyes::kWide;
                l.mouth = Mouth::kOh;
            }
            if (state != kDeviceStateIdle && f != Feeling::kSleepy) {
                l.dot_color = kGrey;  // starting, Wi-Fi setup, activating, upgrading
            }
            break;
    }
    return l;
}

void RobotFaceDisplay::ApplyLook(const Look& l) {
    look_ = l;
    look_applied_ = true;
    blink_start_ms_ = 0;

    bool arc_eyes = l.eyes == Eyes::kHappy;
    int w[2] = {96, 96}, h[2] = {136, 136}, tx = 0, ty = 0;
    switch (l.eyes) {
        case Eyes::kWide: w[0] = w[1] = 104; h[0] = h[1] = 148; break;
        case Eyes::kThinking: w[0] = w[1] = 92; h[0] = h[1] = 124; tx = 22; ty = -26; break;
        case Eyes::kConfused: h[1] = 92; break;
        case Eyes::kSad: w[0] = w[1] = 92; h[0] = h[1] = 96; ty = 22; break;   // low, half-closed
        case Eyes::kClosed: w[0] = w[1] = 100; h[0] = h[1] = 14; ty = 16; break;
        default: break;
    }
    for (int i = 0; i < 2; i++) {
        eye_h_[i] = h[i];
        lv_obj_set_size(eye_[i], w[i], h[i]);
        if (arc_eyes) {
            lv_obj_add_flag(eye_[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_remove_flag(eye_arc_[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_remove_flag(eye_[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(eye_arc_[i], LV_OBJ_FLAG_HIDDEN);
        }
        if (l.eyes == Eyes::kClosed) {
            lv_obj_add_flag(eye_hi_[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_remove_flag(eye_hi_[i], LV_OBJ_FLAG_HIDDEN);
        }
        if (l.blush) {
            lv_obj_remove_flag(blush_[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(blush_[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
    base_tx_ = tx;
    base_ty_ = ty;
    applied_tx_ = tx + (int)cur_gaze_x_;
    applied_ty_ = ty + (int)cur_gaze_y_;
    lv_obj_set_style_translate_x(eyes_row_, applied_tx_, 0);
    lv_obj_set_style_translate_y(eyes_row_, applied_ty_, 0);

    for (lv_obj_t* m : {mouth_smile_, mouth_big_, mouth_talk_, mouth_flat_, mouth_oh_}) {
        lv_obj_add_flag(m, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_t* mouth = mouth_smile_;
    switch (l.mouth) {
        case Mouth::kBigSmile: mouth = mouth_big_; break;
        case Mouth::kTalk: mouth = mouth_talk_; lv_obj_set_height(mouth_talk_, 42); break;
        case Mouth::kOh: mouth = mouth_oh_; break;
        case Mouth::kFlat:
            mouth = mouth_flat_;
            lv_obj_set_width(mouth_flat_, l.eyes == Eyes::kWide ? 40 : 52);
            break;
        case Mouth::kSleep: mouth = mouth_flat_; lv_obj_set_width(mouth_flat_, 36); break;
        default: break;
    }
    lv_obj_remove_flag(mouth, LV_OBJ_FLAG_HIDDEN);

    auto show = [](lv_obj_t* o, bool on) {
        if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    };
    show(bars_row_, l.bars);
    show(dots_row_, l.dots);
    show(zz_[0], l.zz);
    show(zz_[1], l.zz);

    const Palette& pal = *static_cast<const Palette*>(PaletteFor());
    uint32_t bg = (l.zz && !image_mode_) ? pal.sleep_bg : pal.bg;
    if (container_) lv_obj_set_style_bg_color(container_, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_hex(bg), 0);
    lv_obj_set_style_bg_color(chip_dot_, lv_color_hex(l.dot_color), 0);
}

void RobotFaceDisplay::TimerCb(lv_timer_t* timer) {
    static_cast<RobotFaceDisplay*>(lv_timer_get_user_data(timer))->Tick();
}

void RobotFaceDisplay::Tick() {
    // LVGL sends PRESSED and RELEASED to the input device's callbacks but not PRESSING:
    // follow a press here (every ~33 ms) for the gestures that need the finger's path
    // (pull to refresh in the apps).
    if (touch_indev_ != nullptr && !locked_.load() && upgrade_cover_ == nullptr &&
        lv_indev_get_state(touch_indev_) == LV_INDEV_STATE_PRESSED) {
        lv_point_t p = {0, 0};
        lv_indev_get_point(touch_indev_, &p);
        bool covered = (settings_ && settings_->IsOpen()) || phone_.shade_open() || kiosk::PadOpen();
        home_.apps().OnTouch(LV_EVENT_PRESSING, p, covered);
    }
    if (++panel_ticks_ % 12 == 0) {  // ~400 ms
        inactive_ms_ = lv_display_get_inactive_time(nullptr);
        TickPanels();
    }
    // Over-the-air update: flash writes stall the PSRAM frame buffer, so redraw as little
    // as possible (a still screen whose percentage changes about once a second).
    if (upgrade_cover_ != nullptr) return;
    uint32_t now = lv_tick_get();
    Look l = ComputeLook();
    if (!look_applied_ || !(l == look_)) {
        ApplyLook(l);
    }

    // Emoji pack from the admin's theme generator: show its image for the
    // current state/emotion instead of the drawn face.
    {
        std::string want = ImageNameFor(look_);
        if (!HasImage(want)) want = "neutral";
        bool use_images = HasImage(want);
        if (use_images != image_mode_) {
            image_mode_ = use_images;
            shown_image_.clear();
            ShowImageFace(image_mode_);
        }
        if (image_mode_) {
            if (want != shown_image_) {
                shown_image_ = want;
                LcdDisplay::SetEmotion(want.c_str());
            }
            return;  // nothing of the drawn face to animate
        }
    }

    // Ease the eyes towards where the visitor is (not while asleep or thinking).
    {
        bool follow = look_.eyes != Eyes::kClosed && look_.eyes != Eyes::kThinking;
        float tx = follow ? gaze_x_.load() / 1000.0f * 30.0f : 0;
        float ty = follow ? gaze_y_.load() / 1000.0f * 18.0f : 0;
        cur_gaze_x_ += (tx - cur_gaze_x_) * 0.18f;
        cur_gaze_y_ += (ty - cur_gaze_y_) * 0.18f;
        int ax = base_tx_ + (int)lroundf(cur_gaze_x_);
        int ay = base_ty_ + (int)lroundf(cur_gaze_y_);
        if (ax != applied_tx_ || ay != applied_ty_) {
            applied_tx_ = ax;
            applied_ty_ = ay;
            lv_obj_set_style_translate_x(eyes_row_, ax, 0);
            lv_obj_set_style_translate_y(eyes_row_, ay, 0);
        }
    }

    // Blink every 3-6 s while the eyes are open.
    bool can_blink = look_.eyes == Eyes::kOpen || look_.eyes == Eyes::kWide ||
                     look_.eyes == Eyes::kConfused || look_.eyes == Eyes::kSad;
    if (can_blink) {
        if (next_blink_ms_ == 0) next_blink_ms_ = now + 2500;
        if (blink_start_ms_ == 0 && (int32_t)(now - next_blink_ms_) >= 0) {
            blink_start_ms_ = now;
            next_blink_ms_ = now + 3000 + lv_rand(0, 3000);
        }
        if (blink_start_ms_ != 0) {
            constexpr uint32_t kBlinkMs = 180;
            uint32_t t = now - blink_start_ms_;
            float k = 0;
            if (t >= kBlinkMs) {
                blink_start_ms_ = 0;
            } else {
                float x = (float)t / kBlinkMs;
                k = x < 0.5f ? x * 2 : (1 - x) * 2;
            }
            for (int i = 0; i < 2; i++) {
                int h = (int)(eye_h_[i] * (1.0f - 0.92f * k));
                if (h < 10) h = 10;
                lv_obj_set_height(eye_[i], h);
                if (h < 60) lv_obj_add_flag(eye_hi_[i], LV_OBJ_FLAG_HIDDEN);
                else lv_obj_remove_flag(eye_hi_[i], LV_OBJ_FLAG_HIDDEN);
            }
        }
    }

    if (look_.mouth == Mouth::kTalk) {
        float target;
        if (RobotProfileStore::Instance().lip_sync()) {
            // mouth follows the loudness of the voice being played
            int level = Application::GetInstance().GetAudioService().GetOutputLevel();
            target = 8.0f + level * 0.46f;               // 8..54 px
        } else {
            target = 14.0f + 28.0f * fabsf(sinf(now / 110.0f));
        }
        mouth_h_ += (target - mouth_h_) * 0.45f;
        lv_obj_set_height(mouth_talk_, (int)mouth_h_);
    }
    if (look_.bars) {
        for (int i = 0; i < 5; i++) {
            lv_obj_set_height(bar_[i], 10 + (int)(30 * fabsf(sinf(now / 150.0f + i * 0.8f))));
        }
    }
    if (look_.dots) {
        for (int i = 0; i < 3; i++) {
            float s = 0.5f + 0.5f * sinf(now / 220.0f - i * 0.9f);
            lv_obj_set_style_opa(dot_[i], (lv_opa_t)(50 + 205 * s), 0);
        }
    }
    if (look_.zz) {
        for (int i = 0; i < 2; i++) {
            float p = fmodf(now / 2600.0f + i * 0.35f, 1.0f);
            float o = p < 0.5f ? p * 2 : (1 - p) * 2;
            lv_obj_set_style_opa(zz_[i], (lv_opa_t)(255 * o), 0);
            lv_obj_set_style_translate_y(zz_[i], (int)(12 - 36 * p), 0);
        }
    }
}

bool RobotFaceDisplay::SetEmotion(const char* emotion) {
    DisplayLockGuard lock(this);
    std::string next = emotion != nullptr ? emotion : "neutral";
    if (next != emotion_) {
        ESP_LOGI("RobotFace", "emotion: %s", next.c_str());  // visible in the on-screen log
    }
    emotion_ = next;
    return true;
}

void RobotFaceDisplay::SetStatus(const char* status) {
    if (IsClock(status)) {
        DisplayLockGuard lock(this);
        if (clock_label_ != nullptr) lv_label_set_text(clock_label_, status);
        return;
    }
    std::string ready;
    if (status != nullptr && strcmp(status, Lang::Strings::STANDBY) == 0) {
        // The stock font has no "ẵ", so avoid "sẵn sàng".
        ready = robot_name_.empty() ? "Mời bạn hỏi" : robot_name_ + " đang chờ";
        status = ready.c_str();
    } else {
        status = ToVietnamese(status);
    }
    LvglDisplay::SetStatus(status);
}

void RobotFaceDisplay::ShowNotification(const char* notification, int duration_ms) {
    LvglDisplay::ShowNotification(ToVietnamese(notification), duration_ms);
}

// The firmware's UI language is chosen at build time (English in CI), so the
// receptionist face translates the common status lines itself.
const char* RobotFaceDisplay::ToVietnamese(const char* text) {
    if (text == nullptr) return text;
    static const struct { const char* from; const char* to; } kTable[] = {
        {Lang::Strings::CONNECTING, "Đang kết nối..."},
        {Lang::Strings::LISTENING, "Đang nghe..."},
        {Lang::Strings::SPEAKING, "Đang trả lời..."},
        {Lang::Strings::LOADING_PROTOCOL, "Đang đăng nhập..."},
        {Lang::Strings::INITIALIZING, "Đang khởi động..."},
        {Lang::Strings::CHECKING_NEW_VERSION, "Đang kiểm tra cập nhật..."},
        {Lang::Strings::REGISTERING_NETWORK, "Đang chờ mạng..."},
        {Lang::Strings::ACTIVATION, "Kích hoạt"},
        {Lang::Strings::UPGRADING, "Đang cập nhật..."},
        {Lang::Strings::UPGRADE_FAILED, "Cập nhật thất bại"},
        {Lang::Strings::SCANNING_WIFI, "Đang quét Wi-Fi..."},
        {Lang::Strings::WIFI_CONFIG_MODE, "Cài đặt Wi-Fi"},
        {Lang::Strings::ENTERING_WIFI_CONFIG_MODE, "Đang vào cài đặt Wi-Fi..."},
        {Lang::Strings::CONNECTION_SUCCESSFUL, "Kết nối thành công"},
        {Lang::Strings::SERVER_NOT_FOUND, "Đang tìm máy chủ"},
        {Lang::Strings::SERVER_NOT_CONNECTED, "Chưa kết nối được máy chủ"},
        {Lang::Strings::SERVER_TIMEOUT, "Máy chủ phản hồi chậm"},
        {Lang::Strings::SERVER_ERROR, "Gửi thất bại, kiểm tra mạng"},
        {Lang::Strings::LOADING_ASSETS, "Đang tải tài nguyên..."},
        {Lang::Strings::PLEASE_WAIT, "Vui lòng đợi..."},
        {Lang::Strings::MUTED, "Đã tắt tiếng"},
        {Lang::Strings::MAX_VOLUME, "Âm lượng tối đa"},
    };
    for (const auto& row : kTable) {
        if (strcmp(text, row.from) == 0) return row.to;
    }
    return text;
}

void RobotFaceDisplay::SetRobotName(const std::string& name) {
    DisplayLockGuard lock(this);
    robot_name_ = name;
    if (name_label_ != nullptr) {
        lv_label_set_text(name_label_, name.c_str());
    }
    UpdateSpeakerLabel();
}

void RobotFaceDisplay::UpdateSpeakerLabel() {
    if (speaker_label_ == nullptr) return;
    if (last_role_ == "user") {
        lv_label_set_text(speaker_label_, "Khách");
        lv_obj_remove_flag(speaker_label_, LV_OBJ_FLAG_HIDDEN);
    } else if (last_role_ == "assistant" && !robot_name_.empty()) {
        lv_label_set_text(speaker_label_, robot_name_.c_str());
        lv_obj_remove_flag(speaker_label_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(speaker_label_, LV_OBJ_FLAG_HIDDEN);  // system messages, or no name yet
    }
}

void RobotFaceDisplay::SetChatMessage(const char* role, const char* content) {
    if (role != nullptr && content != nullptr && strcmp(role, "system") == 0 &&
        Application::GetInstance().GetDeviceState() == kDeviceStateUpgrading) {
        int pct = atoi(content);   // "37% 64KB/s"
        if (pct > 0 || content[0] == '0') upgrade_percent_ = pct;
        return;   // shown on the still update screen, nothing else to redraw
    }
    {
        DisplayLockGuard lock(this);
        last_role_ = role != nullptr ? role : "";
        UpdateSpeakerLabel();
    }
    LcdDisplay::SetChatMessage(role, content);
    DisplayLockGuard lock(this);
    if (bottom_bar_ != nullptr) {
        if (landscape_) lv_obj_align(bottom_bar_, LV_ALIGN_RIGHT_MID, -20, 30);
        else lv_obj_align(bottom_bar_, LV_ALIGN_BOTTOM_MID, 0, -54);
    }
}

void RobotFaceDisplay::SetPreviewImage(std::unique_ptr<LvglImage> image) {
    LcdDisplay::SetPreviewImage(std::move(image));
    DisplayLockGuard lock(this);
    if (face_ == nullptr || preview_image_ == nullptr) return;
    // A camera snapshot temporarily replaces the face.
    if (lv_obj_has_flag(preview_image_, LV_OBJ_FLAG_HIDDEN)) {
        ShowImageFace(image_mode_);
    } else {
        lv_obj_add_flag(face_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(emoji_box_, LV_OBJ_FLAG_HIDDEN);
    }
}

void RobotFaceDisplay::SetTheme(Theme* theme) {
    LcdDisplay::SetTheme(theme);
    if (face_ != nullptr) {
        DisplayLockGuard lock(this);
        ApplyStyle();
        look_applied_ = false;
    }
}

void RobotFaceDisplay::LookAt(float x, float y) {
    auto clamp = [](float v) { return v < -1 ? -1.0f : (v > 1 ? 1.0f : v); };
    gaze_x_.store((int)(clamp(x) * 1000));
    gaze_y_.store((int)(clamp(y) * 1000));
}

std::string RobotFaceDisplay::ImageNameFor(const Look& look) const {
    auto state = Application::GetInstance().GetDeviceState();
    switch (state) {
        case kDeviceStateConnecting:
            return "thinking";
        case kDeviceStateListening:
            return "neutral";
        case kDeviceStateFatalError:
            return "confused";
        default:
            break;
    }
    if (look.zz) return "sleepy";
    return emotion_.empty() ? "neutral" : emotion_;
}

bool RobotFaceDisplay::HasImage(const std::string& name) {
    if (name == probed_name_) return probed_ok_;
    auto theme = static_cast<LvglTheme*>(current_theme_);
    auto collection = theme != nullptr ? theme->emoji_collection() : nullptr;
    bool ok = false;
    if (collection != nullptr) {
        // Looking up a name the pack lacks logs a warning, so remember the answer.
        static std::string last_missing;
        if (name != last_missing) {
            ok = collection->GetEmojiImage(name.c_str()) != nullptr;
            if (!ok) last_missing = name;
        }
    }
    probed_name_ = name;
    probed_ok_ = ok;
    return ok;
}

void RobotFaceDisplay::ShowImageFace(bool on) {
    if (on) {
        lv_obj_add_flag(face_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(emoji_box_, LV_OBJ_FLAG_HIDDEN);
        const Palette& pal = *static_cast<const Palette*>(PaletteFor());
        if (container_) lv_obj_set_style_bg_color(container_, lv_color_hex(pal.bg), 0);
        lv_obj_set_style_bg_color(lv_screen_active(), lv_color_hex(pal.bg), 0);
    } else {
        lv_obj_add_flag(emoji_box_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(face_, LV_OBJ_FLAG_HIDDEN);
        look_applied_ = false;  // repaint the drawn face
    }
}
