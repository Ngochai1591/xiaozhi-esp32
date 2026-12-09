#include "settings_panel.h"

#include "board.h"
#include "audio_codec.h"
#include "backlight.h"
#include "quick_state.h"
#include "ui_skin.h"
#include "robot_profile.h"
#include "kiosk.h"

#include <wifi_manager.h>

#include <string>

namespace {

constexpr uint32_t kNavy = 0x1F2A44;
constexpr uint32_t kMuted = 0x6B7D90;
constexpr uint32_t kAccent = 0x2F80ED;
constexpr uint32_t kWarn = 0xE8833A;
constexpr uint32_t kAutoCloseMs = 45000;

lv_obj_t* PlainBox(lv_obj_t* parent) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

}  // namespace

lv_obj_t* SettingsPanel::MakeRow(lv_obj_t* parent) {
    lv_obj_t* row = PlainBox(parent);
    lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    return row;
}

lv_obj_t* SettingsPanel::MakeButton(lv_obj_t* parent, const char* text, uint32_t color,
                                    lv_event_cb_t cb) {
    lv_obj_t* btn = lv_button_create(parent);
    lv_obj_set_size(btn, lv_pct(100), 64);
    lv_obj_set_style_radius(btn, 16, 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(color), 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, this);
    lv_obj_t* label = lv_label_create(btn);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_obj_center(label);
    return label;
}

void SettingsPanel::Open(const lv_font_t* font) {
    if (root_ != nullptr) {
        return;
    }
    if (kiosk::Locked()) {
        kiosk::Guard([this, font]() { Open(font); });
        return;
    }
    auto& board = Board::GetInstance();
    opened_ms_ = lv_tick_get();

    // Dimmed backdrop that swallows touches meant for the face behind it.
    root_ = lv_obj_create(lv_layer_top());
    lv_obj_set_size(root_, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_style_bg_color(root_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(root_, LV_OPA_50, 0);
    lv_obj_set_style_border_width(root_, 0, 0);
    lv_obj_set_style_radius(root_, 0, 0);
    lv_obj_remove_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(root_, LV_OBJ_FLAG_CLICKABLE);
    if (font != nullptr) {
        lv_obj_set_style_text_font(root_, font, 0);
    }
    lv_obj_set_style_text_color(root_, lv_color_hex(kNavy), 0);

    lv_obj_t* card = lv_obj_create(root_);
    lv_obj_set_width(card, LV_HOR_RES - 40 < 460 ? LV_HOR_RES - 40 : 460);
    lv_obj_set_height(card, LV_SIZE_CONTENT);
    lv_obj_set_style_max_height(card, LV_VER_RES - 30, 0);
    lv_obj_set_style_radius(card, 24, 0);
    lv_obj_set_style_bg_color(card, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(card, 0, 0);
    lv_obj_set_style_pad_all(card, 24, 0);
    lv_obj_set_style_pad_row(card, 16, 0);
    lv_obj_set_scroll_dir(card, LV_DIR_VER);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_center(card);

    lv_obj_t* title = lv_label_create(card);
    lv_label_set_text(title, "Cài đặt");

    // Volume
    lv_obj_t* row = MakeRow(card);
    lv_label_set_text(lv_label_create(row), "Âm lượng");
    volume_value_ = lv_label_create(row);
    lv_obj_set_style_text_color(volume_value_, lv_color_hex(kMuted), 0);
    int volume = 70;
    if (auto* codec = board.GetAudioCodec()) volume = codec->output_volume();
    lv_label_set_text_fmt(volume_value_, "%d", volume);
    lv_obj_t* slider = lv_slider_create(card);
    lv_obj_set_width(slider, lv_pct(100));
    lv_slider_set_range(slider, 0, 100);
    lv_slider_set_value(slider, volume, LV_ANIM_OFF);
    lv_obj_add_event_cb(slider, OnVolume, LV_EVENT_VALUE_CHANGED, this);

    // Brightness
    row = MakeRow(card);
    lv_label_set_text(lv_label_create(row), "Độ sáng");
    brightness_value_ = lv_label_create(row);
    lv_obj_set_style_text_color(brightness_value_, lv_color_hex(kMuted), 0);
    int brightness = 80;
    if (auto* backlight = board.GetBacklight()) brightness = backlight->brightness();
    lv_label_set_text_fmt(brightness_value_, "%d", brightness);
    slider = lv_slider_create(card);
    lv_obj_set_width(slider, lv_pct(100));
    lv_slider_set_range(slider, 10, 100);  // never fully dark: staff could not find it
    lv_slider_set_value(slider, brightness, LV_ANIM_OFF);
    lv_obj_add_event_cb(slider, OnBrightness, LV_EVENT_VALUE_CHANGED, this);

    // Mic sensitivity: lower it in a noisy room so only someone close by is heard
    row = MakeRow(card);
    lv_label_set_text(lv_label_create(row), "Độ nhạy mic");
    mic_value_ = lv_label_create(row);
    lv_obj_set_style_text_color(mic_value_, lv_color_hex(kMuted), 0);
    int gain = QuickState::Get().mic_gain_x10.load() / 10;
    lv_label_set_text_fmt(mic_value_, "%d dB", gain);
    slider = lv_slider_create(card);
    lv_obj_set_width(slider, lv_pct(100));
    lv_slider_set_range(slider, 18, 42);
    lv_slider_set_value(slider, gain, LV_ANIM_OFF);
    lv_obj_add_event_cb(slider, OnMicGain, LV_EVENT_VALUE_CHANGED, this);
    lv_obj_add_event_cb(slider, OnMicGainDone, LV_EVENT_RELEASED, this);

    // On-screen log
    row = MakeRow(card);
    lv_label_set_text(lv_label_create(row), "Hiện log");
    lv_obj_t* sw = lv_switch_create(row);
    lv_obj_set_size(sw, 80, 44);
    if (cb_.get_show_logs && cb_.get_show_logs()) lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(sw, OnLogs, LV_EVENT_VALUE_CHANGED, this);

    // Dark theme (black visor, glowing eyes)
    row = MakeRow(card);
    lv_label_set_text(lv_label_create(row), "Giao diện tối");
    lv_obj_t* dark = lv_switch_create(row);
    lv_obj_set_size(dark, 80, 44);
    if (cb_.get_dark && cb_.get_dark()) lv_obj_add_state(dark, LV_STATE_CHECKED);
    lv_obj_add_event_cb(dark, OnDark, LV_EVENT_VALUE_CHANGED, this);

    // Look: Windows Phone / iPhone (select box). The robot face is the assistant app.
    row = MakeRow(card);
    lv_label_set_text(lv_label_create(row), "Giao diện");
    style_dd_ = lv_dropdown_create(row);
    lv_dropdown_set_options(style_dd_, "Windows Phone\niPhone");
    lv_dropdown_set_selected(style_dd_, CurrentStyle());
    lv_obj_set_width(style_dd_, 250);
    if (font != nullptr) {
        lv_obj_t* list = lv_dropdown_get_list(style_dd_);
        if (list) lv_obj_set_style_text_font(list, font, 0);
    }
    if (StyleForcedByAdmin()) {
        lv_dropdown_set_text(style_dd_, "Do admin chọn");
        lv_obj_add_state(style_dd_, LV_STATE_DISABLED);
    }
    lv_obj_add_event_cb(style_dd_, OnStyle, LV_EVENT_VALUE_CHANGED, this);

    // Accent colour (tiles, toggles, calendar)
    lv_label_set_text(lv_label_create(card), "Màu nhấn");
    lv_obj_t* acc = PlainBox(card);
    lv_obj_set_size(acc, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(acc, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(acc, 10, 0);
    lv_obj_set_style_pad_row(acc, 10, 0);
    accents_ = acc;
    for (int i = 0; i < kAccentCount; i++) {
        lv_obj_t* sq = lv_obj_create(acc);
        lv_obj_set_size(sq, 44, 44);
        lv_obj_set_style_radius(sq, 8, 0);
        lv_obj_set_style_bg_color(sq, lv_color_hex(AccentColor(i)), 0);
        lv_obj_set_style_border_color(sq, lv_color_hex(kNavy), 0);
        lv_obj_set_style_border_width(sq, i == QuickState::Get().accent.load() ? 4 : 0, 0);
        lv_obj_remove_flag(sq, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_user_data(sq, (void*)(intptr_t)i);
        lv_obj_add_event_cb(sq, OnAccent, LV_EVENT_CLICKED, this);
    }

    // Landscape screen (the robot lies on its side)
    row = MakeRow(card);
    lv_label_set_text(lv_label_create(row), "Màn hình ngang");
    lv_obj_t* land = lv_switch_create(row);
    lv_obj_set_size(land, 80, 44);
    if (cb_.get_landscape && cb_.get_landscape()) lv_obj_add_state(land, LV_STATE_CHECKED);
    lv_obj_add_event_cb(land, OnLandscape, LV_EVENT_VALUE_CHANGED, this);

    // Crowded places: the wake word counts only while someone near looks at the robot
    row = MakeRow(card);
    lv_label_set_text(lv_label_create(row), "Chỉ nghe khi có người nhìn");
    lv_obj_t* look = lv_switch_create(row);
    lv_obj_set_size(look, 80, 44);
    if (QuickState::Get().look_to_talk.load()) lv_obj_add_state(look, LV_STATE_CHECKED);
    lv_obj_add_event_cb(look, [](lv_event_t* e) {
        auto* sw = static_cast<lv_obj_t*>(lv_event_get_current_target(e));
        auto& q = QuickState::Get();
        q.look_to_talk = lv_obj_has_state(sw, LV_STATE_CHECKED);
        q.Save();
    }, LV_EVENT_VALUE_CHANGED, nullptr);

    // Chế độ lễ tân: quick panel, settings and power menu behind a PIN (kiosk.h)
    row = MakeRow(card);
    lv_obj_t* kiosk_label = lv_label_create(row);
    lv_label_set_text(kiosk_label, kiosk::ForcedByAdmin() ? "Chế độ lễ tân (admin)" : "Chế độ lễ tân (PIN)");
    kiosk_sw_ = lv_switch_create(row);
    lv_obj_set_size(kiosk_sw_, 80, 44);
    if (kiosk::Enabled()) lv_obj_add_state(kiosk_sw_, LV_STATE_CHECKED);
    if (kiosk::ForcedByAdmin()) lv_obj_add_state(kiosk_sw_, LV_STATE_DISABLED);
    lv_obj_add_event_cb(kiosk_sw_, OnKiosk, LV_EVENT_VALUE_CHANGED, this);

    // Wi-Fi
    wifi_label_ = lv_label_create(card);
    lv_obj_set_width(wifi_label_, lv_pct(100));
    lv_label_set_long_mode(wifi_label_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_color(wifi_label_, lv_color_hex(kMuted), 0);
    UpdateWifiInfo();
    wifi_armed_ = false;
    wifi_button_label_ = MakeButton(card, "Đổi Wi-Fi", kWarn, OnWifi);

    MakeButton(card, "Đóng", kAccent, OnClose);
}

void SettingsPanel::Close() {
    if (root_ == nullptr) {
        return;
    }
    lv_obj_delete_async(root_);  // may be called from a button inside it
    root_ = nullptr;
    kiosk_sw_ = nullptr;
    volume_value_ = brightness_value_ = mic_value_ = wifi_label_ = wifi_button_label_ = nullptr;
    style_dd_ = accents_ = nullptr;
    wifi_armed_ = false;
}

void SettingsPanel::Tick() {
    if (root_ == nullptr) {
        return;
    }
    uint32_t now = lv_tick_get();
    // Opened with the BOOT button there was no touch for a long time, so count
    // from the opening too, not only from the last touch.
    uint32_t idle = lv_display_get_inactive_time(nullptr);
    uint32_t since_open = lv_tick_elaps(opened_ms_);
    if ((idle < since_open ? idle : since_open) > kAutoCloseMs) {
        Close();
        return;
    }
    if (wifi_armed_ && now - wifi_armed_ms_ > 5000) {
        wifi_armed_ = false;
        lv_label_set_text(wifi_button_label_, "Đổi Wi-Fi");
    }
    if (now - last_wifi_update_ms_ > 3000) {
        UpdateWifiInfo();
    }
}

void SettingsPanel::UpdateWifiInfo() {
    last_wifi_update_ms_ = lv_tick_get();
    auto& wifi = WifiManager::GetInstance();
    std::string text;
    if (wifi.IsConnected()) {
        text = "Wi-Fi: " + wifi.GetSsid() + "\n" + std::to_string(wifi.GetRssi()) +
               " dBm · " + wifi.GetIpAddress();
    } else {
        text = "Wi-Fi: chưa kết nối";
    }
    lv_label_set_text(wifi_label_, text.c_str());
}

void SettingsPanel::OnVolume(lv_event_t* e) {
    auto* self = static_cast<SettingsPanel*>(lv_event_get_user_data(e));
    int v = lv_slider_get_value(static_cast<lv_obj_t*>(lv_event_get_target(e)));
    if (auto* codec = Board::GetInstance().GetAudioCodec()) codec->SetOutputVolume(v);
    lv_label_set_text_fmt(self->volume_value_, "%d", v);
}

void SettingsPanel::OnBrightness(lv_event_t* e) {
    auto* self = static_cast<SettingsPanel*>(lv_event_get_user_data(e));
    int v = lv_slider_get_value(static_cast<lv_obj_t*>(lv_event_get_target(e)));
    if (auto* backlight = Board::GetInstance().GetBacklight()) backlight->SetBrightness(v, true);
    lv_label_set_text_fmt(self->brightness_value_, "%d", v);
}

void SettingsPanel::OnMicGain(lv_event_t* e) {
    auto* self = static_cast<SettingsPanel*>(lv_event_get_user_data(e));
    int v = lv_slider_get_value(static_cast<lv_obj_t*>(lv_event_get_target(e)));
    if (auto* codec = Board::GetInstance().GetAudioCodec()) codec->SetInputGain((float)v);
    QuickState::Get().mic_gain_x10 = v * 10;
    lv_label_set_text_fmt(self->mic_value_, "%d dB", v);
}

void SettingsPanel::OnMicGainDone(lv_event_t* e) {
    QuickState::Get().Save();   // once, when the finger lifts (not on every step)
}

int SettingsPanel::CurrentStyle() {
    return EffectiveStyle() == UiStyle::kIos ? 1 : 0;
}

void SettingsPanel::OnStyle(lv_event_t* e) {
    auto* self = static_cast<SettingsPanel*>(lv_event_get_user_data(e));
    int choice = (int)lv_dropdown_get_selected(self->style_dd_);
    ApplyStyleChoice(choice, [](void* ctx, bool on) {
        auto* panel = static_cast<SettingsPanel*>(ctx);
        if (panel->cb_.set_home) panel->cb_.set_home(on);
    }, self);
}

void SettingsPanel::OnKiosk(lv_event_t* e) {
    auto* self = static_cast<SettingsPanel*>(lv_event_get_user_data(e));
    if (kiosk::ForcedByAdmin()) return;
    if (lv_obj_has_state(self->kiosk_sw_, LV_STATE_CHECKED)) {
        kiosk::SetupPin([self](bool ok) {
            if (!ok && self->root_ != nullptr && self->kiosk_sw_ != nullptr) {
                lv_obj_remove_state(self->kiosk_sw_, LV_STATE_CHECKED);
            }
        });
    } else {
        kiosk::ClearLocalPin();
    }
}

void SettingsPanel::OnAccent(lv_event_t* e) {
    auto* self = static_cast<SettingsPanel*>(lv_event_get_user_data(e));
    auto* sq = static_cast<lv_obj_t*>(lv_event_get_current_target(e));
    int i = (int)(intptr_t)lv_obj_get_user_data(sq);
    auto& q = QuickState::Get();
    q.accent = i;
    q.Save();
    for (uint32_t c = 0; c < lv_obj_get_child_count(self->accents_); c++) {
        lv_obj_set_style_border_width(lv_obj_get_child(self->accents_, c), (int)c == i ? 4 : 0, 0);
    }
}

void SettingsPanel::OnLogs(lv_event_t* e) {
    auto* self = static_cast<SettingsPanel*>(lv_event_get_user_data(e));
    bool on = lv_obj_has_state(static_cast<lv_obj_t*>(lv_event_get_target(e)), LV_STATE_CHECKED);
    if (self->cb_.set_show_logs) self->cb_.set_show_logs(on);
}

void SettingsPanel::OnDark(lv_event_t* e) {
    auto* self = static_cast<SettingsPanel*>(lv_event_get_user_data(e));
    bool on = lv_obj_has_state(static_cast<lv_obj_t*>(lv_event_get_target(e)), LV_STATE_CHECKED);
    if (self->cb_.set_dark) self->cb_.set_dark(on);
}

void SettingsPanel::OnHome(lv_event_t* e) {
    auto* self = static_cast<SettingsPanel*>(lv_event_get_user_data(e));
    bool on = lv_obj_has_state(static_cast<lv_obj_t*>(lv_event_get_target(e)), LV_STATE_CHECKED);
    if (self->cb_.set_home) self->cb_.set_home(on);
}

void SettingsPanel::OnLandscape(lv_event_t* e) {
    auto* self = static_cast<SettingsPanel*>(lv_event_get_user_data(e));
    bool on = lv_obj_has_state(static_cast<lv_obj_t*>(lv_event_get_target(e)), LV_STATE_CHECKED);
    auto set = self->cb_.set_landscape;
    self->Close();   // the panel is rebuilt for the new screen size next time
    if (set) set(on);
}

void SettingsPanel::OnWifi(lv_event_t* e) {
    auto* self = static_cast<SettingsPanel*>(lv_event_get_user_data(e));
    if (!self->wifi_armed_) {
        self->wifi_armed_ = true;
        self->wifi_armed_ms_ = lv_tick_get();
        lv_label_set_text(self->wifi_button_label_, "Bấm lần nữa để đổi");
        return;
    }
    auto reset = self->cb_.reset_wifi;
    self->Close();
    if (reset) reset();
}

void SettingsPanel::OnClose(lv_event_t* e) {
    static_cast<SettingsPanel*>(lv_event_get_user_data(e))->Close();
}
