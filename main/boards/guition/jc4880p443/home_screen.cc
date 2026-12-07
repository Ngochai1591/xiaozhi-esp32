#include "home_screen.h"

#include "application.h"
#include "assets/lang_config.h"

#include <cJSON.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <material_symbols.h>

#include <cstring>
#include <ctime>
#include <misc/cache/instance/lv_image_cache.h>

#define TAG "HomeScreen"

namespace {
constexpr uint32_t kBg = 0x0B1220;
constexpr uint32_t kTile = 0x1E2A44;
constexpr uint32_t kAccent = 0x5EEAD4;
constexpr uint32_t kText = 0xE8EEF6;
constexpr uint32_t kMuted = 0x9AA8BA;

struct App {
    const char* icon;
    const char* name;
    int action;        // 0 assistant, 1 info app (param), 2 timer, 3 frame, 4 settings
    int param;
};
const App kApps[] = {
    {MATERIAL_SYMBOLS_ROBOT_2, "Trợ lý", 0, 0},
    {MATERIAL_SYMBOLS_DEVICE_THERMOSTAT, "Thời tiết", 1, InfoApps::kWeather},
    {MATERIAL_SYMBOLS_CALENDAR_MONTH, "Lịch", 1, InfoApps::kCalendar},
    {MATERIAL_SYMBOLS_ALARM, "Hẹn giờ", 2, 0},
    {MATERIAL_SYMBOLS_EDIT_SQUARE, "Ghi chú", 1, InfoApps::kNotes},
    {MATERIAL_SYMBOLS_NOTIFICATIONS, "Tin tức", 1, InfoApps::kNews},
    {MATERIAL_SYMBOLS_IMAGE, "Khung ảnh", 3, 0},
    {MATERIAL_SYMBOLS_SETTINGS, "Cài đặt", 4, 0},
};

const char* IconFor(const std::string& name) {
    if (name == "weather") return MATERIAL_SYMBOLS_DEVICE_THERMOSTAT;
    if (name == "calendar") return MATERIAL_SYMBOLS_CALENDAR_MONTH;
    if (name == "mail") return MATERIAL_SYMBOLS_MAIL;
    if (name == "alarm") return MATERIAL_SYMBOLS_ALARM;
    if (name == "star") return MATERIAL_SYMBOLS_STAR;
    if (name == "notify") return MATERIAL_SYMBOLS_NOTIFICATIONS;
    if (name == "robot") return MATERIAL_SYMBOLS_ROBOT_2;
    return MATERIAL_SYMBOLS_INFO;
}

lv_obj_t* Plain(lv_obj_t* parent) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_style_radius(o, 0, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

lv_obj_t* FullScreen(lv_obj_t* parent, uint32_t color) {
    lv_obj_t* o = Plain(parent);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    return o;
}

// label drawn bigger than the font (transform around its centre)
lv_obj_t* BigLabel(lv_obj_t* parent, int box_w, int box_h, int scale) {
    lv_obj_t* box = Plain(parent);
    lv_obj_set_size(box, box_w, box_h);
    lv_obj_t* l = lv_label_create(box);
    lv_obj_set_style_text_color(l, lv_color_hex(kText), 0);
    lv_obj_set_style_transform_scale(l, scale, 0);
    lv_obj_set_style_transform_pivot_x(l, lv_pct(50), 0);
    lv_obj_set_style_transform_pivot_y(l, lv_pct(50), 0);
    lv_obj_center(l);
    return l;
}

int64_t NowMs() { return esp_timer_get_time() / 1000; }

lv_obj_t* TimerButton(lv_obj_t* parent, const char* text, int id, void* user, lv_event_cb_t cb, bool primary) {
    lv_obj_t* b = lv_button_create(parent);
    lv_obj_set_height(b, 64);
    lv_obj_set_style_radius(b, 32, 0);
    lv_obj_set_style_pad_hor(b, 22, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(primary ? kAccent : kTile), 0);
    lv_obj_set_user_data(b, (void*)(intptr_t)id);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
    lv_obj_t* l = lv_label_create(b);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_color(l, lv_color_hex(primary ? 0x05070C : kText), 0);
    lv_obj_center(l);
    return l;
}
}  // namespace

void HomeScreen::Setup(lv_obj_t* screen, const lv_font_t* icon_font, Callbacks cb) {
    screen_ = screen;
    icon_font_ = icon_font;
    cb_ = std::move(cb);
    Build();
    apps_.Setup(screen_, icon_font_);
    Layout();
}

void HomeScreen::Build() {
    // ---- home screen
    root_ = FullScreen(screen_, kBg);
    wall_ = lv_image_create(root_);
    lv_obj_set_pos(wall_, 0, 0);
    lv_obj_add_flag(wall_, LV_OBJ_FLAG_HIDDEN);

    left_ = Plain(root_);
    lv_obj_set_flex_flow(left_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(left_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(left_, 8, 0);
    clock_ = BigLabel(left_, 330, 120, 768);
    lv_label_set_text(clock_, "--:--");
    date_ = lv_label_create(left_);
    lv_obj_set_style_text_color(date_, lv_color_hex(kText), 0);
    lv_label_set_text(date_, "");
    cards_ = Plain(left_);
    lv_obj_set_flex_flow(cards_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(cards_, 10, 0);
    lv_obj_set_style_pad_top(cards_, 8, 0);

    grid_ = Plain(root_);
    lv_obj_set_flex_flow(grid_, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(grid_, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(grid_, 6, 0);
    for (size_t i = 0; i < sizeof(kApps) / sizeof(kApps[0]); i++) {
        lv_obj_t* tile = Plain(grid_);
        lv_obj_set_size(tile, 108, 124);
        lv_obj_add_flag(tile, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_user_data(tile, (void*)(intptr_t)i);
        lv_obj_add_event_cb(tile, OnApp, LV_EVENT_CLICKED, this);
        lv_obj_t* box = lv_obj_create(tile);
        lv_obj_set_size(box, 78, 78);
        lv_obj_align(box, LV_ALIGN_TOP_MID, 0, 0);
        lv_obj_set_style_radius(box, 22, 0);
        lv_obj_set_style_border_width(box, 0, 0);
        lv_obj_set_style_bg_color(box, lv_color_hex(kApps[i].action == 0 ? kAccent : kTile), 0);
        lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
        lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_remove_flag(box, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_t* icon = lv_label_create(box);
        if (icon_font_) lv_obj_set_style_text_font(icon, icon_font_, 0);
        lv_obj_set_style_text_color(icon, lv_color_hex(kApps[i].action == 0 ? 0x05070C : kText), 0);
        lv_label_set_text(icon, kApps[i].icon);
        lv_obj_center(icon);
        lv_obj_t* name = lv_label_create(tile);
        lv_label_set_text(name, kApps[i].name);
        lv_obj_set_width(name, 190);
        lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(name, lv_color_hex(kText), 0);
        lv_obj_set_style_transform_scale(name, 150, 0);   // ~60% of the 30 px font
        lv_obj_set_style_transform_pivot_x(name, 95, 0);
        lv_obj_set_style_transform_pivot_y(name, 0, 0);
        lv_obj_align(name, LV_ALIGN_TOP_MID, 0, 84);
    }

    // ---- photo frame
    frame_ = FullScreen(screen_, 0x000000);
    lv_obj_add_flag(frame_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(frame_, OnFrameClick, LV_EVENT_CLICKED, this);
    frame_img_ = lv_image_create(frame_);
    lv_obj_set_pos(frame_img_, 0, 0);
    frame_clock_ = lv_label_create(frame_);
    lv_obj_set_style_text_color(frame_clock_, lv_color_white(), 0);
    lv_obj_set_style_bg_color(frame_clock_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(frame_clock_, LV_OPA_50, 0);
    lv_obj_set_style_radius(frame_clock_, 14, 0);
    lv_obj_set_style_pad_hor(frame_clock_, 14, 0);
    lv_obj_set_style_pad_ver(frame_clock_, 4, 0);
    lv_obj_align(frame_clock_, LV_ALIGN_BOTTOM_RIGHT, -16, -16);
    lv_label_set_text(frame_clock_, "");

    // ---- countdown
    timer_ = FullScreen(screen_, kBg);
    lv_obj_set_flex_flow(timer_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(timer_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(timer_, 18, 0);
    lv_obj_t* title = lv_label_create(timer_);
    lv_label_set_text(title, "Hẹn giờ");
    lv_obj_set_style_text_color(title, lv_color_hex(kMuted), 0);
    timer_label_ = BigLabel(timer_, 400, 140, 896);
    lv_label_set_text(timer_label_, "00:00");
    lv_obj_t* row1 = Plain(timer_);
    lv_obj_set_size(row1, lv_pct(96), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row1, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(row1, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row1, 12, 0);
    lv_obj_set_style_pad_row(row1, 12, 0);
    TimerButton(row1, "+1 phút", 1, this, OnTimerButton, false);
    TimerButton(row1, "+5 phút", 5, this, OnTimerButton, false);
    TimerButton(row1, "Pomodoro 25", 25, this, OnTimerButton, false);
    lv_obj_t* row2 = Plain(timer_);
    lv_obj_set_size(row2, lv_pct(96), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row2, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(row2, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(row2, 12, 0);
    lv_obj_set_style_pad_row(row2, 12, 0);
    timer_start_label_ = TimerButton(row2, "Bắt đầu", 100, this, OnTimerButton, true);
    TimerButton(row2, "Đặt lại", 101, this, OnTimerButton, false);
    TimerButton(row2, "Đóng", 102, this, OnTimerButton, false);
}

void HomeScreen::Layout() {
    int w = LV_HOR_RES, h = LV_VER_RES;
    for (lv_obj_t* o : {root_, frame_, timer_}) {
        lv_obj_set_size(o, w, h);
        lv_obj_set_pos(o, 0, 0);
    }
    if (landscape_) {
        lv_obj_set_width(left_, 400);
        lv_obj_set_height(left_, LV_SIZE_CONTENT);
        lv_obj_align(left_, LV_ALIGN_LEFT_MID, 16, 24);
        lv_obj_set_size(grid_, 360, LV_SIZE_CONTENT);
        lv_obj_align(grid_, LV_ALIGN_RIGHT_MID, -12, 24);
    } else {
        lv_obj_set_width(left_, w - 40);
        lv_obj_set_height(left_, LV_SIZE_CONTENT);
        lv_obj_align(left_, LV_ALIGN_TOP_MID, 0, 60);
        lv_obj_set_size(grid_, w - 16, LV_SIZE_CONTENT);
        lv_obj_align(grid_, LV_ALIGN_BOTTOM_MID, 0, -14);
    }
    lv_obj_set_width(cards_, lv_pct(100));
    lv_obj_set_height(cards_, LV_SIZE_CONTENT);
    apps_.Layout();
    FitWallpaper();
    RebuildWidgets();
}

void HomeScreen::SetLandscape(bool on) {
    landscape_ = on;
    if (root_) Layout();
}

bool HomeScreen::SetWidgetsJson(const std::string& json, std::string* error) {
    cJSON* root = cJSON_Parse(json.c_str());
    if (root == nullptr || !cJSON_IsArray(root)) {
        if (root) cJSON_Delete(root);
        if (error) *error = "widgets must be a JSON array";
        return false;
    }
    std::vector<Widget> list;
    cJSON* it = nullptr;
    cJSON_ArrayForEach(it, root) {
        if (list.size() >= 3) break;
        Widget w;
        cJSON* v;
        if (cJSON_IsString(v = cJSON_GetObjectItem(it, "icon"))) w.icon = v->valuestring;
        if (cJSON_IsString(v = cJSON_GetObjectItem(it, "title"))) w.title = std::string(v->valuestring).substr(0, 80);
        if (cJSON_IsString(v = cJSON_GetObjectItem(it, "text"))) w.text = std::string(v->valuestring).substr(0, 120);
        if (!w.title.empty() || !w.text.empty()) list.push_back(w);
    }
    cJSON_Delete(root);
    std::lock_guard<std::mutex> lock(mutex_);
    widgets_ = list;
    widgets_dirty_ = true;
    return true;
}

void HomeScreen::RebuildWidgets() {
    if (cards_ == nullptr) return;
    std::vector<Widget> list;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        list = widgets_;
        widgets_dirty_ = false;
    }
    lv_obj_clean(cards_);
    if (list.empty()) {
        std::string wt, wx;
        if (apps_.WeatherSummary(&wt, &wx)) list.push_back({"weather", wt, wx});
    }
    for (auto& w : list) {
        lv_obj_t* card = lv_obj_create(cards_);
        lv_obj_set_size(card, lv_pct(100), LV_SIZE_CONTENT);
        lv_obj_set_style_radius(card, 18, 0);
        lv_obj_set_style_border_width(card, 0, 0);
        lv_obj_set_style_bg_color(card, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_50, 0);
        lv_obj_set_style_pad_all(card, 12, 0);
        lv_obj_set_style_pad_column(card, 14, 0);
        lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_flex_flow(card, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(card, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_t* icon = lv_label_create(card);
        if (icon_font_) lv_obj_set_style_text_font(icon, icon_font_, 0);
        lv_obj_set_style_text_color(icon, lv_color_hex(kAccent), 0);
        lv_label_set_text(icon, IconFor(w.icon));
        lv_obj_t* col = Plain(card);
        lv_obj_set_flex_grow(col, 1);
        lv_obj_set_height(col, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
        if (!w.title.empty()) {
            lv_obj_t* t = lv_label_create(col);
            lv_obj_set_width(t, lv_pct(100));
            lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
            lv_obj_set_style_text_color(t, lv_color_hex(kText), 0);
            lv_label_set_text(t, w.title.c_str());
        }
        if (!w.text.empty()) {
            lv_obj_t* t = lv_label_create(col);
            lv_obj_set_width(t, lv_pct(100));
            lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
            lv_obj_set_style_text_color(t, lv_color_hex(kMuted), 0);
            lv_label_set_text(t, w.text.c_str());
        }
    }
}

void HomeScreen::SetWallpaper(uint8_t* rgb565, int width, int height) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (src_) heap_caps_free(src_);
    src_ = rgb565;
    src_w_ = width;
    src_h_ = height;
    wall_dirty_ = true;
}

// Scale and crop the decoded picture to cover the screen (nearest pixel).
void HomeScreen::FitWallpaper() {
    if (wall_ == nullptr) return;
    std::lock_guard<std::mutex> lock(mutex_);
    wall_dirty_ = false;
    if (src_ == nullptr) {   // removed: plain background
        lv_image_set_src(wall_, nullptr);
        lv_image_set_src(frame_img_, nullptr);
        lv_obj_add_flag(wall_, LV_OBJ_FLAG_HIDDEN);
        if (fit_) {
            lv_image_cache_drop(&fit_dsc_);
            heap_caps_free(fit_);
            fit_ = nullptr;
        }
        return;
    }
    int w = LV_HOR_RES, h = LV_VER_RES;
    uint8_t* out = (uint8_t*)heap_caps_malloc((size_t)w * h * 2, MALLOC_CAP_SPIRAM);
    if (out == nullptr) {
        ESP_LOGW(TAG, "wallpaper: out of memory");
        return;
    }
    // cover: scale = max(w/sw, h/sh), in 16.16 fixed point as the source step per screen pixel
    uint32_t step_x = ((uint32_t)src_w_ << 16) / w;
    uint32_t step_y = ((uint32_t)src_h_ << 16) / h;
    uint32_t step = step_x < step_y ? step_x : step_y;
    uint32_t off_x = (((uint32_t)src_w_ << 16) - step * w) / 2;
    uint32_t off_y = (((uint32_t)src_h_ << 16) - step * h) / 2;
    const uint16_t* s = (const uint16_t*)src_;
    uint16_t* d = (uint16_t*)out;
    for (int y = 0; y < h; y++) {
        int sy = (int)((off_y + step * y) >> 16);
        const uint16_t* row = s + (size_t)sy * src_w_;
        uint32_t fx = off_x;
        for (int x = 0; x < w; x++, fx += step) {
            *d++ = row[fx >> 16];
        }
    }
    lv_image_set_src(wall_, nullptr);
    lv_image_set_src(frame_img_, nullptr);
    if (fit_) {
        lv_image_cache_drop(&fit_dsc_);
        heap_caps_free(fit_);
    }
    fit_ = out;
    memset(&fit_dsc_, 0, sizeof(fit_dsc_));
    fit_dsc_.header.magic = LV_IMAGE_HEADER_MAGIC;
    fit_dsc_.header.cf = LV_COLOR_FORMAT_RGB565;
    fit_dsc_.header.w = w;
    fit_dsc_.header.h = h;
    fit_dsc_.header.stride = w * 2;
    fit_dsc_.data_size = (uint32_t)w * h * 2;
    fit_dsc_.data = fit_;
    lv_image_set_src(wall_, &fit_dsc_);
    lv_image_set_src(frame_img_, &fit_dsc_);
    lv_obj_remove_flag(wall_, LV_OBJ_FLAG_HIDDEN);
    ESP_LOGI(TAG, "wallpaper %dx%d -> %dx%d", src_w_, src_h_, w, h);
}

void HomeScreen::Show(Mode mode, int info_id) {
    mode_ = mode;
    info_id_ = mode == Mode::kInfo ? info_id : -1;
    auto vis = [](lv_obj_t* o, bool on) {
        if (on) {
            lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(o);
        } else {
            lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
        }
    };
    vis(root_, mode == Mode::kHome);
    vis(frame_, mode == Mode::kFrame);
    vis(timer_, mode == Mode::kTimer);
    apps_.Show(info_id_);
    covering_ = mode != Mode::kAssistant;
    if (mode == Mode::kAssistant) assistant_since_ = lv_tick_get();
    last_minute_ = -1;
}

void HomeScreen::OpenAssistant() {
    hold_home_ = false;
    Show(Mode::kAssistant);
}

void HomeScreen::GoHome() {
    if (!enabled_) return;
    hold_home_ = true;
    hold_home_ms_ = lv_tick_get();
    Show(Mode::kHome);
}


void HomeScreen::UpdateClock() {
    time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    if (t.tm_min == last_minute_) return;
    last_minute_ = t.tm_min;
    if (t.tm_year + 1900 < 2025) {
        lv_label_set_text(clock_, "--:--");
        lv_label_set_text(date_, "");
        lv_label_set_text(frame_clock_, "");
        return;
    }
    static const char* kDays[] = {"Chủ Nhật", "Thứ Hai", "Thứ Ba", "Thứ Tư", "Thứ Năm", "Thứ Sáu", "Thứ Bảy"};
    lv_label_set_text_fmt(clock_, "%02d:%02d", t.tm_hour, t.tm_min);
    lv_label_set_text_fmt(frame_clock_, "%02d:%02d", t.tm_hour, t.tm_min);
    lv_label_set_text_fmt(date_, "%s, %d tháng %d", kDays[t.tm_wday], t.tm_mday, t.tm_mon + 1);
}

void HomeScreen::TickTimer() {
    int left = timer_left_s_;
    if (timer_end_ms_ != 0) {
        int64_t ms = timer_end_ms_ - NowMs();
        left = ms <= 0 ? 0 : (int)((ms + 999) / 1000);
        if (left == 0) {
            timer_end_ms_ = 0;
            timer_left_s_ = 0;
            lv_label_set_text(timer_start_label_, "Bắt đầu");
            Application::GetInstance().PlaySound(Lang::Sounds::OGG_POPUP);
            if (mode_ != Mode::kAssistant) Show(Mode::kTimer);
            ESP_LOGI(TAG, "timer done");
            if (cb_.timer_done) cb_.timer_done();
        }
    }
    static int shown = -1;
    if (left != shown) {
        shown = left;
        lv_label_set_text_fmt(timer_label_, "%02d:%02d", left / 60, left % 60);
    }
}

void HomeScreen::Tick(bool enabled, bool idle, bool dark) {
    if (root_ == nullptr) return;
    dark_ = dark;
    if (!enabled) {
        if (enabled_ || covering_) {
            enabled_ = false;
            Show(Mode::kAssistant);
            covering_ = false;
        }
        return;
    }
    if (!enabled_) {
        enabled_ = true;
        Show(Mode::kHome);
    }
    {
        bool dirty_w, dirty_p;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            dirty_w = widgets_dirty_;
            dirty_p = wall_dirty_;
        }
        if (dirty_p) FitWallpaper();
        if (dirty_w) RebuildWidgets();
    }
    if (hold_home_ && (idle || lv_tick_elaps(hold_home_ms_) > 6000)) hold_home_ = false;
    if (!idle && hold_home_) {
        // the conversation closed by a swipe up is still winding down
    } else if (!idle) {
        if (mode_ != Mode::kAssistant) Show(Mode::kAssistant);
        assistant_since_ = lv_tick_get();
    }
    UpdateClock();
    TickTimer();
    if (mode_ == Mode::kInfo) apps_.Tick();
    // weather card on the home screen when the server sends no cards
    std::string wt, wx;
    if (apps_.WeatherSummary(&wt, &wx) && wt + wx != weather_title_) {
        weather_title_ = wt + wx;
        std::lock_guard<std::mutex> lock(mutex_);
        widgets_dirty_ = true;
    }
}

void HomeScreen::OnApp(lv_event_t* e) {
    auto* self = static_cast<HomeScreen*>(lv_event_get_user_data(e));
    auto* tile = static_cast<lv_obj_t*>(lv_event_get_current_target(e));
    size_t i = (size_t)(intptr_t)lv_obj_get_user_data(tile);
    if (i >= sizeof(kApps) / sizeof(kApps[0])) return;
    const App& app = kApps[i];
    ESP_LOGI(TAG, "app %s", app.name);
    switch (app.action) {
        case 0: self->OpenAssistant(); break;
        case 1: self->Show(Mode::kInfo, app.param); break;
        case 2: self->Show(Mode::kTimer); break;
        case 3: self->Show(Mode::kFrame); break;
        case 4: if (self->cb_.open_settings) self->cb_.open_settings(); break;
    }
}

void HomeScreen::OnFrameClick(lv_event_t* e) {
    static_cast<HomeScreen*>(lv_event_get_user_data(e))->Show(Mode::kHome);
}

void HomeScreen::OnTimerButton(lv_event_t* e) {
    auto* self = static_cast<HomeScreen*>(lv_event_get_user_data(e));
    auto* btn = static_cast<lv_obj_t*>(lv_event_get_current_target(e));
    int id = (int)(intptr_t)lv_obj_get_user_data(btn);
    bool running = self->timer_end_ms_ != 0;
    int left = running ? (int)((self->timer_end_ms_ - NowMs() + 999) / 1000) : self->timer_left_s_;
    switch (id) {
        case 1: case 5: case 25:
            left = (id == 25 ? 0 : left) + id * 60;
            if (left > 99 * 60) left = 99 * 60;
            if (running) self->timer_end_ms_ = NowMs() + (int64_t)left * 1000;
            self->timer_left_s_ = left;
            break;
        case 100:   // start / pause
            if (running) {
                self->timer_left_s_ = left;
                self->timer_end_ms_ = 0;
                lv_label_set_text(self->timer_start_label_, "Tiếp tục");
            } else if (left > 0) {
                self->timer_end_ms_ = NowMs() + (int64_t)left * 1000;
                lv_label_set_text(self->timer_start_label_, "Tạm dừng");
            }
            break;
        case 101:   // reset
            self->timer_end_ms_ = 0;
            self->timer_left_s_ = 0;
            lv_label_set_text(self->timer_start_label_, "Bắt đầu");
            break;
        case 102:   // close (the countdown keeps running)
            self->Show(Mode::kHome);
            break;
    }
    self->TickTimer();
}
