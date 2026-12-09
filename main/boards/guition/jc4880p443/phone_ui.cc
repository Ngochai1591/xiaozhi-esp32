#include "phone_ui.h"

#include "application.h"
#include "assets/lang_config.h"
#include "audio_codec.h"
#include "backlight.h"
#include "board.h"
#include "quick_state.h"
#include "ui_skin.h"
#include "robot_profile.h"
#include "kiosk.h"

#include <esp_log.h>
#include <material_symbols.h>
#include <wifi_manager.h>

#include <cstdio>
#include <ctime>

#define TAG "PhoneUi"

namespace {
constexpr int32_t kTopH = 44;          // status bar / pull-down zone
constexpr int32_t kBottomH = 40;       // home indicator / swipe-up zone
constexpr int32_t kOverlap = 28;       // rounded top of the panel stays off screen
constexpr int32_t kStartDrag = 12;     // px before a press becomes a drag
constexpr int32_t kSwipeUp = 50;       // px up on the home indicator to go home
constexpr int32_t kLeftW = 24;         // left edge zone: swipe right to go back
constexpr uint32_t kAutoCloseMs = 20000;
constexpr size_t kMaxNotes = 8;
constexpr uint32_t kText = 0xE8EEF6;
constexpr uint32_t kMuted = 0x9AA8BA;

const char* kTileIcons[] = {
    MATERIAL_SYMBOLS_WIFI, MATERIAL_SYMBOLS_MIC_OFF, MATERIAL_SYMBOLS_VOLUME_OFF,
    MATERIAL_SYMBOLS_CANCEL, MATERIAL_SYMBOLS_PHOTO_CAMERA, MATERIAL_SYMBOLS_BRIGHTNESS_6,
    MATERIAL_SYMBOLS_REFRESH, MATERIAL_SYMBOLS_HOME, MATERIAL_SYMBOLS_LOCK,
    MATERIAL_SYMBOLS_MIC, MATERIAL_SYMBOLS_MEMORY, MATERIAL_SYMBOLS_SETTINGS,
};

lv_obj_t* Box(lv_obj_t* parent) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_style_radius(o, 0, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    return o;
}

lv_point_t Point() {
    lv_point_t p = {0, 0};
    if (lv_indev_t* in = lv_indev_active()) lv_indev_get_point(in, &p);
    return p;
}

std::string WifiIcon() {
    auto& wifi = WifiManager::GetInstance();
    if (!wifi.IsConnected()) return MATERIAL_SYMBOLS_WIFI_OFF;
    int rssi = wifi.GetRssi();
    if (rssi >= -60) return MATERIAL_SYMBOLS_WIFI;
    if (rssi >= -72) return MATERIAL_SYMBOLS_WIFI_2_BAR;
    return MATERIAL_SYMBOLS_WIFI_1_BAR;
}

const char* NoteIcon(const std::string& key) {
    if (key == "timer") return MATERIAL_SYMBOLS_ALARM;
    if (key == "wifi") return MATERIAL_SYMBOLS_WIFI_OFF;
    if (key == "message") return MATERIAL_SYMBOLS_CHAT_BUBBLE;
    if (key == "weather") return MATERIAL_SYMBOLS_DEVICE_THERMOSTAT;
    return MATERIAL_SYMBOLS_NOTIFICATIONS;
}

bool ClockValid(struct tm* t) {
    time_t now = time(nullptr);
    localtime_r(&now, t);
    return t->tm_year + 1900 >= 2025;
}

lv_obj_t* SmallLabel(lv_obj_t* parent, const char* text, int32_t width, uint32_t color) {
    // 16 px font, wrapped and centred inside `width` pixels
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_width(l, width);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_text_font(l, CurrentSkin().small, 0);
    lv_label_set_text(l, text);
    return l;
}
}  // namespace

void PhoneUi::Setup(const lv_font_t* text_font, const lv_font_t* icon_font, Callbacks cb) {
    text_font_ = text_font;
    icon_font_ = icon_font;
    cb_ = std::move(cb);

    top_ = Box(lv_layer_top());
    lv_obj_add_flag(top_, LV_OBJ_FLAG_CLICKABLE);
    if (text_font_) lv_obj_set_style_text_font(top_, text_font_, 0);
    lv_obj_add_event_cb(top_, OnTop, LV_EVENT_ALL, this);
    time_ = lv_label_create(top_);
    lv_label_set_text(time_, "");
    lv_obj_align(time_, LV_ALIGN_LEFT_MID, 18, 0);
    icons_ = lv_label_create(top_);
    if (icon_font_) lv_obj_set_style_text_font(icons_, icon_font_, 0);
    lv_obj_set_style_text_letter_space(icons_, 6, 0);
    lv_label_set_text(icons_, "");
    lv_obj_align(icons_, LV_ALIGN_RIGHT_MID, -16, 0);

    bottom_ = Box(lv_layer_top());
    lv_obj_add_flag(bottom_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(bottom_, OnBottom, LV_EVENT_ALL, this);
    pill_ = Box(bottom_);
    lv_obj_set_size(pill_, 140, 6);
    lv_obj_set_style_radius(pill_, 3, 0);
    lv_obj_set_style_bg_opa(pill_, LV_OPA_80, 0);
    lv_obj_align(pill_, LV_ALIGN_CENTER, 0, 4);
    lv_obj_add_flag(bottom_, LV_OBJ_FLAG_HIDDEN);

    left_ = Box(lv_layer_top());
    lv_obj_add_flag(left_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(left_, OnLeft, LV_EVENT_ALL, this);
    lv_obj_add_flag(left_, LV_OBJ_FLAG_HIDDEN);

    Relayout();
    UpdateStatus();
}

void PhoneUi::Relayout() {
    if (top_ == nullptr) return;
    CloseShade(false);
    HidePowerMenu();
    lv_obj_set_size(top_, LV_HOR_RES, kTopH);
    lv_obj_set_pos(top_, 0, 0);
    lv_obj_set_size(bottom_, LV_HOR_RES, kBottomH);
    lv_obj_set_pos(bottom_, 0, LV_VER_RES - kBottomH);
    lv_obj_set_size(left_, kLeftW, LV_VER_RES - kTopH - kBottomH);
    lv_obj_set_pos(left_, 0, kTopH);
}

// ---------------------------------------------------------------- status bar
void PhoneUi::UpdateStatus() {
    struct tm t;
    char buf[24] = "";
    if (ClockValid(&t)) snprintf(buf, sizeof(buf), "%02d:%02d", t.tm_hour, t.tm_min);
    if (last_time_ != buf) {
        last_time_ = buf;
        lv_label_set_text(time_, buf);
    }
    auto& q = QuickState::Get();
    std::string icons;
    if (cb_.camera_active && cb_.camera_active()) icons += MATERIAL_SYMBOLS_PHOTO_CAMERA;
    if (q.mic_off) icons += MATERIAL_SYMBOLS_MIC_OFF;
    if (q.silent) icons += MATERIAL_SYMBOLS_VOLUME_OFF;
    if (q.dnd) icons += MATERIAL_SYMBOLS_CANCEL;
    if (unread_ > 0) icons += MATERIAL_SYMBOLS_NOTIFICATIONS;
    auto state = Application::GetInstance().GetDeviceState();
    if (state == kDeviceStateListening) icons += MATERIAL_SYMBOLS_MIC;
    else if (state == kDeviceStateSpeaking) icons += MATERIAL_SYMBOLS_VOLUME_UP;
    icons += WifiIcon();
    if (icons != last_icons_) {
        last_icons_ = icons;
        lv_label_set_text(icons_, icons.c_str());
    }
    uint32_t color = cb_.status_color ? cb_.status_color() : kText;
    if (color != last_color_ || last_color_ == 0) {
        last_color_ = color;
        lv_obj_set_style_text_color(time_, lv_color_hex(color), 0);
        lv_obj_set_style_text_color(icons_, lv_color_hex(color), 0);
        lv_obj_set_style_bg_color(pill_, lv_color_hex(color), 0);
    }
}

void PhoneUi::Tick() {
    if (top_ == nullptr) return;
    // Wi-Fi dropped: notification
    bool up = WifiManager::GetInstance().IsConnected();
    if (up) wifi_seen_ = true;
    if (wifi_seen_ && wifi_was_up_ && !up) Post("wifi", "Mất Wi-Fi", "Đang kết nối lại...");
    wifi_was_up_ = up;
    // notifications posted from other tasks
    {
        std::vector<Note> fresh;
        bool sound;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            fresh.swap(pending_);
            sound = pending_sound_;
            pending_sound_ = false;
        }
        if (!fresh.empty()) {
            for (auto& n : fresh) notes_list_.insert(notes_list_.begin(), n);
            if (notes_list_.size() > kMaxNotes) notes_list_.resize(kMaxNotes);
            if (shade_ == nullptr) unread_ += fresh.size();
            else RebuildNotes();
            if (sound && !QuickState::Get().dnd.load()) {
                Application::GetInstance().PlaySound(Lang::Sounds::OGG_POPUP);
            }
        }
    }
    UpdateStatus();
    bool bar = shade_ == nullptr && power_ == nullptr && cb_.show_home_bar && cb_.show_home_bar();
    // both looks: swipe up from the bottom or right from the left edge to go back;
    // the iPhone look shows the home indicator
    for (lv_obj_t* zone : {bottom_, left_}) {
        if (bar == lv_obj_has_flag(zone, LV_OBJ_FLAG_HIDDEN)) {
            if (bar) lv_obj_remove_flag(zone, LV_OBJ_FLAG_HIDDEN);
            else lv_obj_add_flag(zone, LV_OBJ_FLAG_HIDDEN);
        }
    }
    bool pill = CurrentSkin().ios;
    if (pill == lv_obj_has_flag(pill_, LV_OBJ_FLAG_HIDDEN)) {
        if (pill) lv_obj_remove_flag(pill_, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(pill_, LV_OBJ_FLAG_HIDDEN);
    }
    if (shade_ != nullptr && panel_ != nullptr) {
        UpdateShadeInfo();
        RefreshTiles();
        uint32_t idle = lv_display_get_inactive_time(nullptr);
        uint32_t since_open = lv_tick_elaps(opened_ms_);
        if ((idle < since_open ? idle : since_open) > kAutoCloseMs && target_ != 0) CloseShade(true);
    }
}

void PhoneUi::Post(const std::string& icon, const std::string& title, const std::string& text, bool sound) {
    std::lock_guard<std::mutex> lock(mutex_);
    pending_.push_back({icon, title.substr(0, 120), text.substr(0, 240)});
    if (pending_.size() > kMaxNotes) pending_.erase(pending_.begin());
    if (sound) pending_sound_ = true;
}

// ---------------------------------------------------------------- gestures
void PhoneUi::OnTop(lv_event_t* e) {
    auto* self = static_cast<PhoneUi*>(lv_event_get_user_data(e));
    lv_event_code_t code = lv_event_get_code(e);
    lv_point_t p = Point();
    if (code == LV_EVENT_PRESSED) {
        self->press_y_ = p.y;
        self->dragging_ = false;
        // Chế độ lễ tân: no pulling the panel down, a PIN first (on release)
        self->pin_first_ = self->shade_ == nullptr && kiosk::Locked();
    } else if (self->pin_first_) {
        if (code == LV_EVENT_RELEASED) {
            self->pin_first_ = false;
            kiosk::Guard([self]() { self->OpenShade(); });
        } else if (code == LV_EVENT_PRESS_LOST) {
            self->pin_first_ = false;
        }
    } else if (code == LV_EVENT_PRESSING) {
        int32_t dy = p.y - self->press_y_;
        if (!self->dragging_ && dy > kStartDrag) {
            self->dragging_ = true;
            if (self->shade_ == nullptr) self->BuildShade();
        }
        if (self->dragging_ && self->panel_ != nullptr && self->panel_h_ > kOverlap) {
            lv_anim_delete(self, nullptr);
            self->SetProgress(dy * 1000 / (self->panel_h_ - kOverlap));
        }
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        if (self->dragging_) {
            self->AnimateTo(self->progress_ > 300 ? 1000 : 0);
        } else if (code == LV_EVENT_RELEASED) {
            if (self->shade_ == nullptr) self->OpenShade();   // a tap opens it too
            else self->CloseShade(true);
        }
        self->dragging_ = false;
    }
}

void PhoneUi::OnBottom(lv_event_t* e) {
    auto* self = static_cast<PhoneUi*>(lv_event_get_user_data(e));
    lv_event_code_t code = lv_event_get_code(e);
    lv_point_t p = Point();
    if (code == LV_EVENT_PRESSED) {
        self->press_y_ = p.y;
    } else if (code == LV_EVENT_PRESSING) {
        int32_t dy = self->press_y_ - p.y;   // upwards
        if (dy < 0) dy = 0;
        if (dy > 80) dy = 80;
        lv_obj_align(self->pill_, LV_ALIGN_CENTER, 0, 4 - dy / 3);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        lv_obj_align(self->pill_, LV_ALIGN_CENTER, 0, 4);
        if (self->press_y_ - p.y >= kSwipeUp) {
            ESP_LOGI(TAG, "swipe up: home");
            if (self->cb_.swipe_home) self->cb_.swipe_home();
        }
    }
}

void PhoneUi::OnLeft(lv_event_t* e) {
    auto* self = static_cast<PhoneUi*>(lv_event_get_user_data(e));
    lv_event_code_t code = lv_event_get_code(e);
    lv_point_t p = Point();
    if (code == LV_EVENT_PRESSED) {
        self->press_x_ = p.x;
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        if (p.x - self->press_x_ >= kSwipeUp) {
            ESP_LOGI(TAG, "swipe right: back");
            if (self->cb_.swipe_home) self->cb_.swipe_home();
        }
    }
}

std::vector<std::pair<std::string, std::string>> PhoneUi::Recent(size_t max) const {
    std::vector<std::pair<std::string, std::string>> out;
    for (size_t i = 0; i < notes_list_.size() && i < max; i++) {
        out.push_back({notes_list_[i].title, notes_list_[i].text});
    }
    return out;
}

void PhoneUi::OnPanelDrag(lv_event_t* e) {
    auto* self = static_cast<PhoneUi*>(lv_event_get_user_data(e));
    lv_event_code_t code = lv_event_get_code(e);
    lv_point_t p = Point();
    if (code == LV_EVENT_PRESSED) {
        self->press_y_ = p.y;
        self->drag_from_ = self->progress_;
        self->dragging_ = false;
    } else if (code == LV_EVENT_PRESSING) {
        int32_t dy = p.y - self->press_y_;
        if (!self->dragging_ && dy < -kStartDrag) self->dragging_ = true;
        if (self->dragging_ && self->panel_h_ > kOverlap) {
            lv_anim_delete(self, nullptr);
            self->SetProgress(self->drag_from_ + dy * 1000 / (self->panel_h_ - kOverlap));
        }
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        if (self->dragging_) self->AnimateTo(self->progress_ < 750 ? 0 : 1000);
        self->dragging_ = false;
    }
}

void PhoneUi::OnBackdrop(lv_event_t* e) {
    auto* self = static_cast<PhoneUi*>(lv_event_get_user_data(e));
    if (lv_event_get_target(e) == self->shade_) self->CloseShade(true);
}

// ---------------------------------------------------------------- quick panel
void PhoneUi::OpenShade() {
    if (shade_ == nullptr) BuildShade();
    AnimateTo(1000);
}

void PhoneUi::BuildShade() {
    if (shade_ != nullptr) return;
    int32_t w = LV_HOR_RES, h = LV_VER_RES;
    bool wide = w > h;
    opened_ms_ = lv_tick_get();
    unread_ = 0;

    shade_ = Box(lv_layer_top());
    lv_obj_set_size(shade_, w, h);
    lv_obj_set_pos(shade_, 0, 0);
    lv_obj_set_style_bg_color(shade_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(shade_, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(shade_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(shade_, OnBackdrop, LV_EVENT_CLICKED, this);
    if (text_font_) lv_obj_set_style_text_font(shade_, text_font_, 0);
    lv_obj_set_style_text_color(shade_, lv_color_hex(kText), 0);

    panel_ = Box(shade_);
    lv_obj_add_flag(panel_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(panel_, OnPanelDrag, LV_EVENT_ALL, this);
    lv_obj_set_width(panel_, w);
    lv_obj_set_height(panel_, LV_SIZE_CONTENT);
    const Skin& sk = CurrentSkin();
    lv_obj_set_style_bg_color(panel_, lv_color_hex(sk.panel_bg), 0);
    lv_obj_set_style_bg_opa(panel_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(panel_, sk.ios ? kOverlap : 0, 0);
    lv_obj_set_style_pad_top(panel_, kOverlap + 12, 0);
    lv_obj_set_style_pad_hor(panel_, 18, 0);
    lv_obj_set_style_pad_bottom(panel_, 4, 0);
    lv_obj_set_style_pad_row(panel_, 10, 0);
    lv_obj_set_flex_flow(panel_, LV_FLEX_FLOW_COLUMN);

    // time + date, Wi-Fi
    lv_obj_t* head = Box(panel_);
    lv_obj_set_size(head, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    shade_time_ = lv_label_create(head);
    lv_obj_set_style_text_color(shade_time_, lv_color_hex(kText), 0);
    shade_date_ = lv_label_create(head);
    lv_obj_set_style_text_color(shade_date_, lv_color_hex(kMuted), 0);
    shade_wifi_ = lv_label_create(panel_);
    lv_obj_set_width(shade_wifi_, lv_pct(100));
    lv_label_set_long_mode(shade_wifi_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_color(shade_wifi_, lv_color_hex(kMuted), 0);

    // tiles: 4 per row standing, 6 lying
    int per_row = wide ? 6 : 4;
    int32_t gap = 10;
    int32_t tw = (w - 36 - gap * (per_row - 1)) / per_row;
    int32_t th = 92;
    lv_obj_t* grid = Box(panel_);
    lv_obj_set_size(grid, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(grid, gap, 0);
    lv_obj_set_style_pad_row(grid, gap, 0);
    for (int i = 0; i < kTileCount; i++) {
        lv_obj_t* t = lv_obj_create(grid);
        lv_obj_set_size(t, tw, th);
        lv_obj_set_style_radius(t, sk.tile_radius, 0);
        lv_obj_set_style_border_width(t, 0, 0);
        lv_obj_set_style_pad_all(t, 0, 0);
        lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
        lv_obj_remove_flag(t, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_user_data(t, (void*)(intptr_t)i);
        lv_obj_add_event_cb(t, OnTile, LV_EVENT_CLICKED, this);
        lv_obj_t* icon = lv_label_create(t);
        if (icon_font_) lv_obj_set_style_text_font(icon, icon_font_, 0);
        lv_label_set_text(icon, kTileIcons[i]);
        lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, 6);
        lv_obj_t* name = SmallLabel(t, TileName(i).c_str(), tw - 8, kText);
        lv_obj_align(name, LV_ALIGN_TOP_MID, 0, 40);
        tiles_[i] = t;
        tile_names_[i] = name;
    }

    // brightness + volume (one row each standing, side by side lying)
    auto& board = Board::GetInstance();
    lv_obj_t* sliders = Box(panel_);
    lv_obj_set_size(sliders, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(sliders, wide ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_column(sliders, 24, 0);
    lv_obj_set_style_pad_row(sliders, 4, 0);
    auto slider_row = [&](const char* icon, int min, int value, lv_event_cb_t cb) {
        lv_obj_t* row = Box(sliders);
        lv_obj_set_height(row, 50);
        if (wide) lv_obj_set_flex_grow(row, 1);
        else lv_obj_set_width(row, lv_pct(100));
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(row, 16, 0);
        lv_obj_set_style_pad_hor(row, 8, 0);
        lv_obj_t* l = lv_label_create(row);
        if (icon_font_) lv_obj_set_style_text_font(l, icon_font_, 0);
        lv_obj_set_style_text_color(l, lv_color_hex(kText), 0);   // the theme gives boxes dark text
        lv_label_set_text(l, icon);
        lv_obj_t* s = lv_slider_create(row);
        lv_obj_set_flex_grow(s, 1);
        lv_obj_set_height(s, 14);
        lv_slider_set_range(s, min, 100);
        lv_slider_set_value(s, value, LV_ANIM_OFF);
        lv_obj_set_style_bg_color(s, lv_color_hex(sk.tile_off), LV_PART_MAIN);
        lv_obj_set_style_bg_color(s, lv_color_hex(sk.accent), LV_PART_INDICATOR);
        if (!sk.ios) {
            lv_obj_set_style_radius(s, 0, LV_PART_MAIN);
            lv_obj_set_style_radius(s, 0, LV_PART_INDICATOR);
            lv_obj_set_style_radius(s, 0, LV_PART_KNOB);
        }
        lv_obj_set_style_bg_color(s, lv_color_white(), LV_PART_KNOB);
        lv_obj_add_event_cb(s, cb, LV_EVENT_VALUE_CHANGED, this);
        return s;
    };
    int brightness = 80;
    if (auto* backlight = board.GetBacklight()) brightness = backlight->brightness();
    slider_row(MATERIAL_SYMBOLS_BRIGHTNESS_6, 10, brightness, OnBrightness);
    int volume = 70;
    if (auto* codec = board.GetAudioCodec()) volume = codec->output_volume();
    volume_slider_ = slider_row(MATERIAL_SYMBOLS_VOLUME_UP, 0, volume, OnVolume);

    // notifications
    lv_obj_t* nhead = Box(panel_);
    lv_obj_set_size(nhead, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(nhead, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(nhead, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t* nt = lv_label_create(nhead);
    lv_obj_set_style_text_color(nt, lv_color_hex(kMuted), 0);
    lv_label_set_text(nt, "Thông báo");
    lv_obj_t* clear = lv_label_create(nhead);
    lv_obj_set_style_text_color(clear, lv_color_hex(sk.accent), 0);
    lv_label_set_text(clear, "Xoá hết");
    lv_obj_add_flag(clear, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(clear, 16);
    lv_obj_add_event_cb(clear, OnClearNotes, LV_EVENT_CLICKED, this);
    notes_ = Box(panel_);
    lv_obj_set_size(notes_, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(notes_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(notes_, 8, 0);
    lv_obj_add_flag(notes_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(notes_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(notes_, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(notes_, LV_SCROLLBAR_MODE_OFF);

    // handle: drag it (or anywhere on the panel) up to close
    lv_obj_t* handle = Box(panel_);
    lv_obj_set_size(handle, lv_pct(100), 26);
    lv_obj_t* bar = Box(handle);
    lv_obj_set_size(bar, 90, 6);
    lv_obj_set_style_radius(bar, 3, 0);
    lv_obj_set_style_bg_color(bar, lv_color_hex(kMuted), 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_center(bar);

    // the notification list gets what is left of the screen and scrolls
    lv_obj_update_layout(panel_);
    int32_t without = lv_obj_get_height(panel_) - lv_obj_get_height(notes_);
    int32_t room = h + kOverlap - 8 - without;
    if (room < 70) room = 70;
    lv_obj_set_style_max_height(notes_, room, 0);
    RebuildNotes();
    UpdateShadeInfo();
    RefreshTiles();
    lv_obj_update_layout(panel_);
    panel_h_ = lv_obj_get_height(panel_);
    if (panel_h_ <= kOverlap) panel_h_ = kOverlap + 1;
    SetProgress(0);
    lv_obj_add_flag(bottom_, LV_OBJ_FLAG_HIDDEN);
    ESP_LOGI(TAG, "quick panel %dx%d", (int)w, (int)panel_h_);
}

void PhoneUi::RebuildNotes() {
    if (notes_ == nullptr) return;
    const Skin& sk = CurrentSkin();
    lv_obj_clean(notes_);
    if (notes_list_.empty()) {
        lv_obj_t* l = lv_label_create(notes_);
        lv_obj_set_style_text_color(l, lv_color_hex(kMuted), 0);
        lv_label_set_text(l, "Không có thông báo");
        return;
    }
    for (size_t i = 0; i < notes_list_.size(); i++) {
        const Note& n = notes_list_[i];
        lv_obj_t* card = Box(notes_);
        lv_obj_set_size(card, lv_pct(100), LV_SIZE_CONTENT);
        lv_obj_set_style_bg_color(card, lv_color_hex(sk.tile_off), 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(card, sk.ios ? 16 : 0, 0);
        lv_obj_set_style_pad_all(card, 10, 0);
        lv_obj_set_style_pad_column(card, 12, 0);
        lv_obj_set_flex_flow(card, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
        lv_obj_t* icon = lv_label_create(card);
        if (icon_font_) lv_obj_set_style_text_font(icon, icon_font_, 0);
        lv_obj_set_style_text_color(icon, lv_color_hex(sk.accent), 0);
        lv_label_set_text(icon, NoteIcon(n.icon));
        lv_obj_t* col = Box(card);
        lv_obj_set_flex_grow(col, 1);
        lv_obj_set_height(col, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
        lv_obj_t* title = lv_label_create(col);
        lv_obj_set_width(title, lv_pct(100));
        lv_obj_set_style_text_color(title, lv_color_hex(kText), 0);
        lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
        lv_label_set_text(title, n.title.c_str());
        if (!n.text.empty()) {
            lv_obj_t* text = lv_label_create(col);
            lv_obj_set_width(text, lv_pct(100));
            lv_label_set_long_mode(text, LV_LABEL_LONG_WRAP);
            lv_obj_set_style_text_color(text, lv_color_hex(kMuted), 0);
            lv_label_set_text(text, n.text.c_str());
        }
        lv_obj_t* x = lv_label_create(card);
        if (icon_font_) lv_obj_set_style_text_font(x, icon_font_, 0);
        lv_obj_set_style_text_color(x, lv_color_hex(kMuted), 0);
        lv_label_set_text(x, MATERIAL_SYMBOLS_CLOSE);
        lv_obj_add_flag(x, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_ext_click_area(x, 14);
        lv_obj_set_user_data(x, (void*)(intptr_t)i);
        lv_obj_add_event_cb(x, OnNoteClose, LV_EVENT_CLICKED, this);
    }
}

void PhoneUi::OnNoteClose(lv_event_t* e) {
    auto* self = static_cast<PhoneUi*>(lv_event_get_user_data(e));
    auto* x = static_cast<lv_obj_t*>(lv_event_get_current_target(e));
    size_t i = (size_t)(intptr_t)lv_obj_get_user_data(x);
    if (i < self->notes_list_.size()) self->notes_list_.erase(self->notes_list_.begin() + i);
    // rebuild after this event: the button is inside the list being cleaned
    lv_async_call([](void* p) { static_cast<PhoneUi*>(p)->RebuildNotes(); }, self);
}

void PhoneUi::OnClearNotes(lv_event_t* e) {
    auto* self = static_cast<PhoneUi*>(lv_event_get_user_data(e));
    self->notes_list_.clear();
    self->RebuildNotes();
}

void PhoneUi::SetProgress(int32_t p) {
    if (p < 0) p = 0;
    if (p > 1000) p = 1000;
    progress_ = p;
    if (panel_ == nullptr) return;
    int32_t y = -panel_h_ + (panel_h_ - kOverlap) * p / 1000;
    lv_obj_set_pos(panel_, 0, y);
    lv_obj_set_style_bg_opa(shade_, (lv_opa_t)(150 * p / 1000), 0);
}

void PhoneUi::AnimateTo(int32_t target) {
    if (shade_ == nullptr) return;
    target_ = target;
    lv_anim_delete(this, nullptr);
    if (progress_ == target) {
        if (target == 0) DestroyShade();
        return;
    }
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, this);
    lv_anim_set_user_data(&a, this);
    lv_anim_set_values(&a, progress_, target);
    lv_anim_set_duration(&a, 200);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&a, [](void* var, int32_t v) { static_cast<PhoneUi*>(var)->SetProgress(v); });
    lv_anim_set_completed_cb(&a, [](lv_anim_t* anim) {
        auto* self = static_cast<PhoneUi*>(lv_anim_get_user_data(anim));
        if (self->target_ == 0) self->DestroyShade();
    });
    lv_anim_start(&a);
}

void PhoneUi::CloseShade(bool animate) {
    if (shade_ == nullptr) return;
    if (animate) {
        AnimateTo(0);
    } else {
        lv_anim_delete(this, nullptr);
        DestroyShade();
    }
}

void PhoneUi::DestroyShade() {
    if (shade_ == nullptr) return;
    lv_obj_delete_async(shade_);   // may be called from an event of one of its children
    shade_ = panel_ = shade_time_ = shade_date_ = shade_wifi_ = volume_slider_ = notes_ = nullptr;
    for (auto& t : tiles_) t = nullptr;
    for (auto& t : tile_names_) t = nullptr;
    progress_ = 0;
    target_ = 0;
}

void PhoneUi::UpdateShadeInfo() {
    struct tm t;
    static const char* kDays[] = {"CN", "T2", "T3", "T4", "T5", "T6", "T7"};
    if (ClockValid(&t)) {
        lv_label_set_text_fmt(shade_time_, "%02d:%02d", t.tm_hour, t.tm_min);
        lv_label_set_text_fmt(shade_date_, "%s, %d/%d", kDays[t.tm_wday], t.tm_mday, t.tm_mon + 1);
    } else {
        lv_label_set_text(shade_time_, "--:--");
        lv_label_set_text(shade_date_, "");
    }
    auto& wifi = WifiManager::GetInstance();
    std::string text = wifi.IsConnected()
        ? wifi.GetSsid() + " · " + std::to_string(wifi.GetRssi()) + " dBm · " + wifi.GetIpAddress()
        : std::string("Chưa kết nối Wi-Fi");
    lv_label_set_text(shade_wifi_, text.c_str());
}

// 0 Windows Phone, 1 iPhone
int PhoneUi::CurrentStyle() {
    return EffectiveStyle() == UiStyle::kIos ? 1 : 0;
}

std::string PhoneUi::TileName(int tile) {
    switch (tile) {
        case kWifi: return "Wi-Fi";
        case kMic: return "Tắt mic";
        case kSilent: return "Im lặng";
        case kDnd: return "Không làm phiền";
        case kCamera: return "Camera";
        case kDark: return "Giao diện tối";
        case kLandscape: return "Xoay ngang";
        case kStyle: return StyleName(CurrentStyle());
        case kAutolock: {
            int m = QuickState::AutolockMinutes(QuickState::Get().autolock.load());
            return m == 0 ? std::string("Tự tắt màn: Tắt")
                          : "Tự tắt màn: " + std::to_string(m) + " phút";
        }
        case kPtt: return "Chạm để nói";
        case kLogs: return "Hiện log";
        default: return "Cài đặt";
    }
}

bool PhoneUi::TileOn(int tile) {
    auto& c = cb_.toggles;
    auto& q = QuickState::Get();
    switch (tile) {
        case kWifi: return WifiManager::GetInstance().IsConnected();
        case kMic: return q.mic_off.load();
        case kSilent: return q.silent.load();
        case kDnd: return q.dnd.load();
        case kCamera: return !q.camera_off.load();
        case kDark: return c.get_dark && c.get_dark();
        case kLandscape: return c.get_landscape && c.get_landscape();
        case kStyle: return CurrentStyle() != 2;
        case kAutolock: return q.autolock.load() > 0;
        case kPtt: return q.ptt.load();
        case kLogs: return c.get_show_logs && c.get_show_logs();
        default: return false;
    }
}

void PhoneUi::RefreshTiles() {
    for (int i = 0; i < kTileCount; i++) {
        lv_obj_t* t = tiles_[i];
        if (t == nullptr) continue;
        bool on = TileOn(i);
        const Skin& sk = CurrentSkin();
        uint32_t fg = on ? sk.tile_on_fg : sk.tile_off_fg;
        lv_obj_set_style_bg_color(t, lv_color_hex(on ? sk.tile_on : sk.tile_off), 0);
        for (uint32_t c = 0; c < lv_obj_get_child_count(t); c++) {
            lv_obj_set_style_text_color(lv_obj_get_child(t, c), lv_color_hex(fg), 0);
        }
    }
    for (int i : {kAutolock, kStyle}) {
        if (tile_names_[i] == nullptr) continue;
        std::string name = TileName(i);
        if (name != lv_label_get_text(tile_names_[i])) lv_label_set_text(tile_names_[i], name.c_str());
    }
}

void PhoneUi::OnTile(lv_event_t* e) {
    auto* self = static_cast<PhoneUi*>(lv_event_get_user_data(e));
    auto* t = static_cast<lv_obj_t*>(lv_event_get_current_target(e));
    int i = (int)(intptr_t)lv_obj_get_user_data(t);
    auto& c = self->cb_.toggles;
    auto& q = QuickState::Get();
    ESP_LOGI(TAG, "tile %d", i);
    switch (i) {
        case kMic:
            q.mic_off = !q.mic_off.load();
            q.Save();
            if (self->cb_.mic_changed) self->cb_.mic_changed();
            break;
        case kSilent: {
            auto* codec = Board::GetInstance().GetAudioCodec();
            if (!q.silent.load()) {
                if (codec && codec->output_volume() > 0) q.volume_before = codec->output_volume();
                if (codec) codec->SetOutputVolume(0);
                q.silent = true;
            } else {
                int v = q.volume_before.load() > 0 ? q.volume_before.load() : 70;
                if (codec) codec->SetOutputVolume(v);
                q.silent = false;
            }
            q.Save();
            if (self->volume_slider_ && codec) {
                lv_slider_set_value(self->volume_slider_, codec->output_volume(), LV_ANIM_OFF);
            }
            break;
        }
        case kDnd:
            q.dnd = !q.dnd.load();
            q.Save();
            break;
        case kCamera:
            q.camera_off = !q.camera_off.load();
            q.Save();
            break;
        case kAutolock:
            q.autolock = (q.autolock.load() + 1) % QuickState::kAutolockSteps;
            q.Save();
            break;
        case kDark:
            if (c.set_dark) c.set_dark(!self->TileOn(kDark));
            break;
        case kStyle:
            // select box: Windows Phone / iPhone / robot face
            self->ShowStylePicker();
            return;
        case kLogs:
            if (c.set_show_logs) c.set_show_logs(!self->TileOn(kLogs));
            break;
        case kLandscape: {
            bool on = !self->TileOn(kLandscape);
            auto set = c.set_landscape;
            self->CloseShade(false);   // rebuilt for the new screen size next time
            if (set) set(on);
            return;
        }
        case kPtt:
            q.ptt = !q.ptt.load();
            q.Save();
            break;
        case kWifi:
        case kSettings: {
            auto open = self->cb_.open_settings;
            self->CloseShade(false);
            if (open) open();
            return;
        }
    }
    self->RefreshTiles();
    self->UpdateStatus();
}

void PhoneUi::OnBrightness(lv_event_t* e) {
    int v = lv_slider_get_value(static_cast<lv_obj_t*>(lv_event_get_target(e)));
    if (auto* backlight = Board::GetInstance().GetBacklight()) backlight->SetBrightness(v, true);
}

void PhoneUi::OnVolume(lv_event_t* e) {
    int v = lv_slider_get_value(static_cast<lv_obj_t*>(lv_event_get_target(e)));
    if (auto* codec = Board::GetInstance().GetAudioCodec()) codec->SetOutputVolume(v);
    auto& q = QuickState::Get();
    if (v > 0 && q.silent.load()) {   // moving the slider ends "silent"
        q.silent = false;
        q.Save();
    }
}

// ---------------------------------------------------------------- power menu
void PhoneUi::ShowPowerMenu() {
    if (power_ != nullptr) return;
    if (kiosk::Locked()) {
        CloseShade(false);
        kiosk::Guard([this]() { ShowPowerMenu(); });
        return;
    }
    CloseShade(false);
    power_ = Box(lv_layer_top());
    lv_obj_set_size(power_, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_pos(power_, 0, 0);
    lv_obj_set_style_bg_color(power_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(power_, LV_OPA_60, 0);
    lv_obj_add_flag(power_, LV_OBJ_FLAG_CLICKABLE);
    if (text_font_) lv_obj_set_style_text_font(power_, text_font_, 0);
    const Skin& sk = CurrentSkin();
    lv_obj_t* card = Box(power_);
    lv_obj_set_width(card, LV_HOR_RES - 80 < 360 ? LV_HOR_RES - 80 : 360);
    lv_obj_set_height(card, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(card, lv_color_hex(sk.panel_bg), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(card, sk.ios ? 24 : 0, 0);
    lv_obj_set_style_pad_all(card, 18, 0);
    lv_obj_set_style_pad_row(card, 12, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_center(card);
    lv_obj_t* title = lv_label_create(card);
    lv_obj_set_width(title, lv_pct(100));
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(kMuted), 0);
    lv_label_set_text(title, "Nút nguồn");
    struct Btn { const char* icon; const char* text; int id; };
    const Btn kButtons[] = {
        {MATERIAL_SYMBOLS_POWER_SETTINGS_NEW, "Tắt màn hình", 0},
        {MATERIAL_SYMBOLS_REFRESH, "Khởi động lại", 1},
        {MATERIAL_SYMBOLS_SETTINGS, "Cài đặt", 2},
        {MATERIAL_SYMBOLS_INFO, "Cập nhật phần mềm", 4},
        {MATERIAL_SYMBOLS_CLOSE, "Huỷ", 3},
    };
    for (auto& b : kButtons) {
        lv_obj_t* btn = lv_button_create(card);
        lv_obj_set_size(btn, lv_pct(100), 64);   // five buttons fit a landscape screen too
        lv_obj_set_style_radius(btn, sk.ios ? 18 : 0, 0);
        lv_obj_set_style_shadow_width(btn, 0, 0);
        lv_obj_set_style_bg_color(btn, lv_color_hex(b.id == 3 ? sk.panel_bg : sk.tile_off), 0);
        lv_obj_set_style_pad_hor(btn, 18, 0);
        lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(btn, 14, 0);
        lv_obj_set_user_data(btn, (void*)(intptr_t)b.id);
        lv_obj_add_event_cb(btn, OnPowerButton, LV_EVENT_CLICKED, this);
        lv_obj_t* icon = lv_label_create(btn);
        if (icon_font_) lv_obj_set_style_text_font(icon, icon_font_, 0);
        lv_obj_set_style_text_color(icon, lv_color_hex(b.id == 1 ? 0xF59E0B : sk.accent), 0);
        lv_label_set_text(icon, b.icon);
        lv_obj_t* label = lv_label_create(btn);
        lv_obj_set_style_text_color(label, lv_color_hex(kText), 0);
        lv_label_set_text(label, b.text);
    }
    lv_obj_add_flag(bottom_, LV_OBJ_FLAG_HIDDEN);
}

void PhoneUi::ShowStylePicker() {
    if (power_ != nullptr) return;
    CloseShade(false);
    if (StyleForcedByAdmin()) {
        Post("message", "Giao diện do admin chọn", "Đổi trong trang agent của admin", false);
        return;
    }
    const Skin& sk = CurrentSkin();
    power_ = Box(lv_layer_top());
    lv_obj_set_size(power_, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_pos(power_, 0, 0);
    lv_obj_set_style_bg_color(power_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(power_, LV_OPA_60, 0);
    lv_obj_add_flag(power_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(power_, [](lv_event_t* e) {   // tap outside: cancel
        auto* self = static_cast<PhoneUi*>(lv_event_get_user_data(e));
        if (lv_event_get_target(e) == self->power_) self->HidePowerMenu();
    }, LV_EVENT_CLICKED, this);
    if (text_font_) lv_obj_set_style_text_font(power_, text_font_, 0);
    lv_obj_t* card = Box(power_);
    lv_obj_set_width(card, LV_HOR_RES - 80 < 380 ? LV_HOR_RES - 80 : 380);
    lv_obj_set_height(card, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(card, lv_color_hex(sk.panel_bg), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(card, sk.ios ? 24 : 0, 0);
    lv_obj_set_style_pad_all(card, 18, 0);
    lv_obj_set_style_pad_row(card, 10, 0);
    lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
    lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_center(card);
    lv_obj_t* title = lv_label_create(card);
    lv_obj_set_style_text_color(title, lv_color_hex(kMuted), 0);
    lv_label_set_text(title, "Giao diện");
    int cur = CurrentStyle();
    for (int i = 0; i < 2; i++) {
        lv_obj_t* btn = lv_button_create(card);
        lv_obj_set_size(btn, lv_pct(100), 72);
        lv_obj_set_style_radius(btn, sk.ios ? 18 : 0, 0);
        lv_obj_set_style_shadow_width(btn, 0, 0);
        lv_obj_set_style_bg_color(btn, lv_color_hex(i == cur ? sk.tile_on : sk.tile_off), 0);
        lv_obj_set_style_pad_hor(btn, 18, 0);
        lv_obj_set_flex_flow(btn, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(btn, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_user_data(btn, (void*)(intptr_t)(10 + i));
        lv_obj_add_event_cb(btn, OnPowerButton, LV_EVENT_CLICKED, this);
        uint32_t fg = i == cur ? sk.tile_on_fg : sk.tile_off_fg;
        lv_obj_t* label = lv_label_create(btn);
        lv_obj_set_style_text_color(label, lv_color_hex(fg), 0);
        lv_label_set_text(label, StyleName(i));
        if (i == cur) {
            lv_obj_t* check = lv_label_create(btn);
            if (icon_font_) lv_obj_set_style_text_font(check, icon_font_, 0);
            lv_obj_set_style_text_color(check, lv_color_hex(fg), 0);
            lv_label_set_text(check, MATERIAL_SYMBOLS_CHECK);
        }
    }
    lv_obj_add_flag(bottom_, LV_OBJ_FLAG_HIDDEN);
}

void PhoneUi::HidePowerMenu() {
    if (power_ == nullptr) return;
    lv_obj_delete_async(power_);
    power_ = nullptr;
}

void PhoneUi::OnPowerButton(lv_event_t* e) {
    auto* self = static_cast<PhoneUi*>(lv_event_get_user_data(e));
    auto* btn = static_cast<lv_obj_t*>(lv_event_get_current_target(e));
    int id = (int)(intptr_t)lv_obj_get_user_data(btn);
    self->HidePowerMenu();
    ESP_LOGI(TAG, "power menu %d", id);
    switch (id) {
        case 0: if (self->cb_.lock) self->cb_.lock(); break;
        case 1: if (self->cb_.reboot) self->cb_.reboot(); break;
        case 2: if (self->cb_.open_settings) self->cb_.open_settings(); break;
        case 4:
            if (self->cb_.check_update) self->cb_.check_update();
            self->Post("info", "Cập nhật phần mềm", "Đang kiểm tra bản mới...", false);
            break;
        case 10: case 11:
            ApplyStyleChoice(id - 10, [](void* ctx, bool on) {
                auto* ui = static_cast<PhoneUi*>(ctx);
                if (ui->cb_.toggles.set_home) ui->cb_.toggles.set_home(on);
            }, self);
            break;
        default: break;
    }
}
