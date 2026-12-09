#include "info_apps.h"

#include "settings.h"
#include "ui_skin.h"

#include <cJSON.h>
#include <esp_log.h>
#include <material_symbols.h>

#include <cstdio>
#include <ctime>

#define TAG "InfoApps"

namespace {
constexpr int32_t kBottom = 44;    // swipe-up zone
constexpr size_t kMaxItems = 12;
constexpr size_t kMaxField = 240;

// Metro: small upper-case header + big light lower-case title. iOS: one large title.
const char* kHeaders[] = {"THỜI TIẾT", "LỊCH", "GHI CHÚ", "TIN TỨC"};
const char* kMetroTitles[] = {"hôm nay", "lịch", "ghi chú", "mới nhất"};
const char* kIosTitles[] = {"Thời tiết", "Lịch", "Ghi chú", "Tin tức"};
const char* kNvs[] = {nullptr, "app_ev", "app_notes", "app_news"};
const char* kWeekdays[] = {"Chủ Nhật", "Thứ Hai", "Thứ Ba", "Thứ Tư", "Thứ Năm", "Thứ Sáu", "Thứ Bảy"};

lv_obj_t* Plain(lv_obj_t* parent) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_set_style_radius(o, 0, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

lv_obj_t* Label(lv_obj_t* parent, const std::string& text, uint32_t color, bool wrap,
                const lv_font_t* font = nullptr) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    if (font) lv_obj_set_style_text_font(l, font, 0);
    if (wrap) {
        lv_obj_set_width(l, lv_pct(100));
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    }
    lv_label_set_text(l, text.c_str());
    return l;
}

// One list entry: a white rounded card (iOS) or plain text with spacing (Metro).
lv_obj_t* Card(lv_obj_t* parent) {
    const Skin& sk = CurrentSkin();
    lv_obj_t* c = Plain(parent);
    lv_obj_set_size(c, lv_pct(100), LV_SIZE_CONTENT);
    if (sk.cards) {
        lv_obj_set_style_bg_color(c, lv_color_hex(sk.card_bg), 0);
        lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(c, sk.card_radius, 0);
        lv_obj_set_style_pad_all(c, 12, 0);
    } else {
        lv_obj_set_style_pad_ver(c, 6, 0);
    }
    lv_obj_set_style_pad_row(c, 2, 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_remove_flag(c, LV_OBJ_FLAG_CLICKABLE);
    return c;
}

// cut a UTF-8 string without splitting a character
std::string Clip(const char* s) {
    std::string out = s ? s : "";
    if (out.size() <= kMaxField) return out;
    size_t n = kMaxField;
    while (n > 0 && (static_cast<unsigned char>(out[n]) & 0xC0) == 0x80) n--;
    return out.substr(0, n);
}

bool Today(struct tm* t) {
    time_t now = time(nullptr);
    localtime_r(&now, t);
    return t->tm_year + 1900 >= 2025;
}

std::string Deg(float v) {
    char buf[16];
    snprintf(buf, sizeof(buf), "%d°", (int)(v < 0 ? v - 0.5f : v + 0.5f));
    return buf;
}

std::string TodayIso() {
    struct tm t;
    if (!Today(&t)) return "";
    char buf[40];
    snprintf(buf, sizeof(buf), "%04d-%02d-%02d", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
    return buf;
}
}  // namespace

void InfoApps::Setup(lv_obj_t* screen, const lv_font_t* icon_font) {
    screen_ = screen;
    icon_font_ = icon_font;
    Load();
    BuildRoots();
}

void InfoApps::BuildRoots() {
    const Skin& sk = CurrentSkin();
    for (int i = 0; i < kCount; i++) {
        lv_obj_t* root = Plain(screen_);
        lv_obj_set_style_bg_color(root, lv_color_hex(sk.app_bg), 0);
        lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
        lv_obj_add_flag(root, LV_OBJ_FLAG_HIDDEN);
        if (sk.ios) {
            header_[i] = nullptr;
            title_[i] = Label(root, kIosTitles[i], sk.app_text, false);
            lv_obj_set_pos(title_[i], 20, 52);
        } else {
            header_[i] = Label(root, kHeaders[i], sk.app_muted, false, sk.small);
            lv_obj_set_pos(header_[i], 20, 52);
            title_[i] = Label(root, kMetroTitles[i], sk.app_text, false, sk.title);
            lv_obj_set_pos(title_[i], 16, 72);
        }
        lv_obj_t* body = Plain(root);
        lv_obj_add_flag(body, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_scroll_dir(body, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(body, LV_SCROLLBAR_MODE_OFF);
        lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_hor(body, sk.ios ? 16 : 20, 0);
        lv_obj_set_style_pad_bottom(body, 12, 0);
        lv_obj_set_style_pad_row(body, sk.ios ? 10 : 6, 0);
        root_[i] = root;
        body_[i] = body;
    }
    Layout();
}

void InfoApps::ApplySkin() {
    for (int i = 0; i < kCount; i++) {
        if (root_[i] != nullptr) lv_obj_delete(root_[i]);
        root_[i] = header_[i] = title_[i] = body_[i] = nullptr;
    }
    BuildRoots();
    if (shown_ >= 0) Show(shown_);
}

void InfoApps::Layout() {
    int32_t w = LV_HOR_RES, h = LV_VER_RES;
    int32_t body_y = CurrentSkin().ios ? 104 : 136;
    for (int i = 0; i < kCount; i++) {
        if (root_[i] == nullptr) continue;
        lv_obj_set_size(root_[i], w, h);
        lv_obj_set_pos(root_[i], 0, 0);
        lv_obj_set_size(body_[i], w, h - body_y - kBottom);
        lv_obj_set_pos(body_[i], 0, body_y);
    }
    std::lock_guard<std::mutex> lock(mutex_);
    for (bool& d : dirty_) d = true;   // the calendar grid depends on the width
}

void InfoApps::Show(int id) {
    if (id != shown_) {
        HidePill();
        pull_on_ = false;
        refreshing_ = -1;
    }
    for (int i = 0; i < kCount; i++) {
        if (root_[i] == nullptr) continue;
        if (i == id) {
            lv_obj_remove_flag(root_[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(root_[i]);
            lv_obj_scroll_to_y(body_[i], 0, LV_ANIM_OFF);
        } else {
            lv_obj_add_flag(root_[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
    shown_ = id;
    if (id >= 0 && id < kCount) Rebuild(id);
}

void InfoApps::Tick() {
    if (shown_ < 0 || shown_ >= kCount) return;
    if (refreshing_ >= 0) {
        if (version_.load() != refresh_ver_) {
            refreshing_ = -1;
            ShowPill("Đã cập nhật");
            done_ms_ = lv_tick_get() | 1;
        } else if (lv_tick_elaps(refresh_ms_) > 10000) {
            refreshing_ = -1;
            ShowPill(shown_ == kWeather ? "Không lấy được thời tiết" : "Chưa có gì mới");
            done_ms_ = lv_tick_get() | 1;
        }
    }
    if (done_ms_ != 0 && lv_tick_elaps(done_ms_) > 1500) {
        done_ms_ = 0;
        HidePill();
    }
    bool dirty;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        dirty = dirty_[shown_];
    }
    struct tm t;
    if (shown_ == kCalendar && Today(&t) && t.tm_yday != built_day_) dirty = true;
    if (dirty) Rebuild(shown_);
}

void InfoApps::Rebuild(int id) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        dirty_[id] = false;
    }
    lv_obj_t* body = body_[id];
    if (body == nullptr) return;
    lv_obj_clean(body);
    switch (id) {
        case kWeather: BuildWeather(body); break;
        case kCalendar: BuildCalendar(body); break;
        case kNotes: {
            std::vector<Item> items;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                items = notes_;
            }
            BuildList(body, items, false, "Chưa có ghi chú. Thêm ghi chú trong trang admin.");
            break;
        }
        case kNews: {
            std::vector<Item> items;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                items = news_;
            }
            BuildList(body, items, true, "Chưa có tin. Server sẽ gửi tin mới xuống.");
            break;
        }
    }
}

// ---------------------------------------------------------------- weather
void InfoApps::BuildWeather(lv_obj_t* body) {
    const Skin& sk = CurrentSkin();
    WeatherData w = Weather();
    if (sk.ios) {
        lv_label_set_text(title_[kWeather], w.place.empty() ? "Thời tiết" : w.place.c_str());
    } else {
        std::string head = w.place.empty() ? std::string("THỜI TIẾT") : "THỜI TIẾT · " + w.place;
        lv_label_set_text(header_[kWeather], head.c_str());
    }
    if (!w.ok) {
        lv_obj_t* c = Card(body);
        Label(c, "Đang tải thời tiết...", sk.app_muted, true);
        return;
    }
    // big temperature + details
    lv_obj_t* top = Plain(body);
    lv_obj_set_size(top, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(top, 18, 0);
    Label(top, Deg(w.temp), sk.app_text, false, sk.big);
    lv_obj_t* info = Plain(top);
    lv_obj_set_size(info, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(info, LV_FLEX_FLOW_COLUMN);
    Label(info, WeatherText(w.code), sk.app_text, false);
    Label(info, "Cao " + Deg(w.hi) + " · Thấp " + Deg(w.lo), sk.app_muted, false);
    Label(info, "Độ ẩm " + std::to_string(w.humidity) + "%", sk.app_muted, false);

    // next hours
    if (!w.hours.empty()) {
        lv_obj_t* hours = Card(body);
        lv_obj_set_flex_flow(hours, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(hours, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        size_t n = w.hours.size() > 5 ? 5 : w.hours.size();
        for (size_t i = 0; i < n; i++) {
            lv_obj_t* col = Plain(hours);
            lv_obj_set_size(col, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
            lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
            lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_remove_flag(col, LV_OBJ_FLAG_CLICKABLE);
            Label(col, std::to_string(w.hours[i].hour) + "h", sk.app_muted, false);
            Label(col, Deg(w.hours[i].temp), sk.app_text, false);
        }
    }
    // next days
    for (auto& d : w.days) {
        lv_obj_t* c = Card(body);
        lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(c, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        Label(c, kWeekdays[d.wday % 7], sk.app_text, false);
        Label(c, WeatherText(d.code), sk.app_muted, false);
        Label(c, Deg(d.hi) + "/" + Deg(d.lo), sk.app_text, false);
    }
    char buf[96] = "";
    if (w.fetched_at > 0) {
        time_t at = (time_t)w.fetched_at;
        struct tm t;
        localtime_r(&at, &t);
        snprintf(buf, sizeof(buf), "Cập nhật %02d:%02d · Open-Meteo", t.tm_hour, t.tm_min);
    }
    Label(body, buf, sk.app_muted, true, sk.small);
}

// ---------------------------------------------------------------- calendar
void InfoApps::BuildCalendar(lv_obj_t* body) {
    const Skin& sk = CurrentSkin();
    struct tm now;
    if (!Today(&now)) {
        lv_obj_t* c = Card(body);
        Label(c, "Chưa có giờ (chờ kết nối mạng).", sk.app_muted, true);
        built_day_ = -1;
        return;
    }
    built_day_ = now.tm_yday;
    char title[48];
    if (sk.ios) snprintf(title, sizeof(title), "Tháng %d, %d", now.tm_mon + 1, now.tm_year + 1900);
    else snprintf(title, sizeof(title), "tháng %d", now.tm_mon + 1);
    lv_label_set_text(title_[kCalendar], title);
    if (header_[kCalendar]) {
        char head[32];
        snprintf(head, sizeof(head), "LỊCH · %d", now.tm_year + 1900);
        lv_label_set_text(header_[kCalendar], head);
    }

    struct tm first = now;
    first.tm_mday = 1;
    first.tm_hour = 12;
    mktime(&first);
    int offset = (first.tm_wday + 6) % 7;    // weeks start on Monday
    struct tm last = now;
    last.tm_mon += 1;
    last.tm_mday = 0;
    last.tm_hour = 12;
    mktime(&last);
    int days = last.tm_mday;

    int32_t cell = (LV_HOR_RES - 40) / 7;
    if (cell > 64) cell = 64;
    lv_obj_t* grid = Plain(body);
    lv_obj_set_size(grid, cell * 7, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_remove_flag(grid, LV_OBJ_FLAG_CLICKABLE);
    if (sk.cards) {
        lv_obj_set_style_bg_color(grid, lv_color_hex(sk.card_bg), 0);
        lv_obj_set_style_bg_opa(grid, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(grid, sk.card_radius, 0);
    }
    static const char* kHead[] = {"T2", "T3", "T4", "T5", "T6", "T7", "CN"};
    auto add = [&](const char* text, uint32_t color, bool today) {
        lv_obj_t* c = Plain(grid);
        lv_obj_set_size(c, cell, 48);
        lv_obj_remove_flag(c, LV_OBJ_FLAG_CLICKABLE);
        if (today) {
            lv_obj_set_style_bg_color(c, lv_color_hex(sk.accent), 0);
            lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
            lv_obj_set_style_radius(c, sk.ios ? 24 : 0, 0);
        }
        lv_obj_t* l = Label(c, text, today ? 0xFFFFFF : color, false);
        lv_obj_center(l);
    };
    for (auto* h : kHead) add(h, sk.app_muted, false);
    for (int i = 0; i < offset; i++) add("", sk.app_text, false);
    for (int d = 1; d <= days; d++) add(std::to_string(d).c_str(), sk.app_text, d == now.tm_mday);

    std::vector<Item> events = TodayEvents();
    Label(body, std::string("Hôm nay, ") + kWeekdays[now.tm_wday], sk.app_muted, false);
    if (events.empty()) {
        lv_obj_t* c = Card(body);
        Label(c, "Không có lịch hẹn.", sk.app_muted, true);
    }
    for (auto& e : events) {
        lv_obj_t* c = Card(body);
        lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(c, 12, 0);
        if (!sk.cards) {   // Metro: accent bar on the left
            lv_obj_set_style_border_side(c, LV_BORDER_SIDE_LEFT, 0);
            lv_obj_set_style_border_width(c, 4, 0);
            lv_obj_set_style_border_color(c, lv_color_hex(sk.accent), 0);
            lv_obj_set_style_pad_left(c, 12, 0);
        }
        if (!e.a.empty()) Label(c, e.a, sk.accent, false);
        lv_obj_t* t = Label(c, e.b, sk.app_text, false);
        lv_obj_set_flex_grow(t, 1);
        lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
    }
}

// ---------------------------------------------------------------- notes / news
void InfoApps::BuildList(lv_obj_t* body, const std::vector<Item>& items, bool news, const char* empty) {
    const Skin& sk = CurrentSkin();
    if (items.empty()) {
        lv_obj_t* c = Card(body);
        Label(c, empty, sk.app_muted, true);
        return;
    }
    for (auto& it : items) {
        lv_obj_t* c = Card(body);
        Label(c, it.a, sk.app_text, true);
        std::string meta = it.b;
        if (news && !it.c.empty()) meta += (meta.empty() ? "" : " · ") + it.c;
        if (!meta.empty()) Label(c, meta, sk.app_muted, true, sk.small);
    }
}

// ---------------------------------------------------------------- data
bool InfoApps::Parse(const std::string& json, const char* ka, const char* kb, const char* kc,
                     std::vector<Item>* out, std::string* error) {
    cJSON* arr = cJSON_Parse(json.c_str());
    if (!cJSON_IsArray(arr)) {
        if (arr) cJSON_Delete(arr);
        if (error) *error = "expected a JSON array";
        return false;
    }
    out->clear();
    cJSON* it = nullptr;
    cJSON_ArrayForEach(it, arr) {
        if (out->size() >= kMaxItems) break;
        if (!cJSON_IsObject(it)) continue;
        auto get = [&](const char* key) -> std::string {
            if (key == nullptr) return "";
            cJSON* v = cJSON_GetObjectItem(it, key);
            return cJSON_IsString(v) ? Clip(v->valuestring) : std::string();
        };
        Item item{get(ka), get(kb), get(kc)};
        if (item.a.empty() && item.b.empty()) continue;
        out->push_back(item);
    }
    cJSON_Delete(arr);
    return true;
}

void InfoApps::Load() {
    Settings robot("robot", false);
    std::string err;
    std::vector<Item> v;
    if (Parse(robot.GetString(kNvs[kCalendar], "[]"), "time", "title", "date", &v, &err)) events_ = v;
    if (Parse(robot.GetString(kNvs[kNotes], "[]"), "text", "meta", nullptr, &v, &err)) notes_ = v;
    if (Parse(robot.GetString(kNvs[kNews], "[]"), "title", "source", "time", &v, &err)) news_ = v;
}

static void SaveList(const char* key, const std::string& json) {
    Settings robot("robot", true);
    robot.SetString(key, json.size() < 3900 ? json : std::string("[]"));
}

// ---------------------------------------------------------------- pull to refresh
void InfoApps::ShowPill(const char* text) {
    if (shown_ < 0 || shown_ >= kCount || root_[shown_] == nullptr) return;
    const Skin& sk = CurrentSkin();
    if (pill_ == nullptr) {
        pill_ = Plain(root_[shown_]);
        lv_obj_set_size(pill_, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_style_bg_color(pill_, lv_color_hex(sk.app_text), 0);
        lv_obj_set_style_bg_opa(pill_, LV_OPA_80, 0);
        lv_obj_set_style_radius(pill_, 20, 0);
        lv_obj_set_style_pad_hor(pill_, 18, 0);
        lv_obj_set_style_pad_ver(pill_, 8, 0);
        lv_obj_remove_flag(pill_, LV_OBJ_FLAG_CLICKABLE);
        pill_label_ = Label(pill_, "", sk.app_bg, false, sk.small);
    }
    lv_label_set_text(pill_label_, text);
    lv_obj_move_foreground(pill_);
    int32_t body_y = sk.ios ? 104 : 136;
    int32_t pull = pull_on_ ? (pull_dy_ > 120 ? 120 : pull_dy_) / 3 : 20;
    lv_obj_align(pill_, LV_ALIGN_TOP_MID, 0, body_y - 8 + pull);
}

void InfoApps::HidePill() {
    if (pill_ != nullptr) lv_obj_delete(pill_);
    pill_ = pill_label_ = nullptr;
    done_ms_ = 0;
}

void InfoApps::OnTouch(lv_event_code_t code, lv_point_t p, bool covered) {
    if (shown_ < 0 || shown_ >= kCount || body_[shown_] == nullptr) return;
    constexpr int32_t kPull = 90;   // px down before letting go refreshes
    if (code == LV_EVENT_PRESSED) {
        int32_t body_y = lv_obj_get_y(body_[shown_]);
        pull_on_ = !covered && refreshing_ < 0 && p.y > body_y && p.y < (int32_t)LV_VER_RES - kBottom &&
                   lv_obj_get_scroll_y(body_[shown_]) <= 0;
        pull_y0_ = p.y;
        pull_dy_ = 0;
        ESP_LOGI(TAG, "pull: press app %d at y=%d (body y=%d, scroll %d, covered %d) -> %s", shown_, (int)p.y,
                 (int)body_y, (int)lv_obj_get_scroll_y(body_[shown_]), covered, pull_on_ ? "tracking" : "ignored");
    } else if (!pull_on_) {
        return;
    } else if (code == LV_EVENT_PRESSING) {
        // the list scrolled down instead (finger going up first): not a refresh
        if (lv_obj_get_scroll_y(body_[shown_]) > 4) {
            ESP_LOGI(TAG, "pull: the list scrolled instead");
            pull_on_ = false;
            if (done_ms_ == 0) HidePill();
            return;
        }
        pull_dy_ = p.y - pull_y0_;
        if (pull_dy_ > 24) {
            done_ms_ = 0;
            ShowPill(pull_dy_ >= kPull ? "Thả để làm mới" : "Kéo xuống để làm mới");
        }
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        if (code == LV_EVENT_RELEASED && lv_obj_get_scroll_y(body_[shown_]) <= 4) pull_dy_ = p.y - pull_y0_;
        bool go = code == LV_EVENT_RELEASED && pull_dy_ >= kPull;
        ESP_LOGI(TAG, "pull: %s after %d px -> %s", code == LV_EVENT_RELEASED ? "released" : "lost",
                 (int)pull_dy_, go ? "refresh" : "too short");
        pull_on_ = false;
        if (!go) {
            if (done_ms_ == 0) HidePill();
            return;
        }
        ESP_LOGI(TAG, "pull to refresh: app %d", shown_);
        refreshing_ = shown_;
        refresh_ms_ = lv_tick_get();
        refresh_ver_ = version_.load();
        ShowPill("Đang làm mới...");
        if (refresh_) refresh_(shown_);
    }
}

bool InfoApps::SetEvents(const std::string& json, std::string* error) {
    std::vector<Item> v;
    if (!Parse(json, "time", "title", "date", &v, error)) return false;
    SaveList(kNvs[kCalendar], json);
    std::lock_guard<std::mutex> lock(mutex_);
    events_ = v;
    dirty_[kCalendar] = true;
    version_++;
    return true;
}

bool InfoApps::SetNotes(const std::string& json, std::string* error) {
    std::vector<Item> v;
    if (!Parse(json, "text", "meta", nullptr, &v, error)) return false;
    SaveList(kNvs[kNotes], json);
    std::lock_guard<std::mutex> lock(mutex_);
    notes_ = v;
    dirty_[kNotes] = true;
    version_++;
    return true;
}

bool InfoApps::SetNews(const std::string& json, std::string* error) {
    std::vector<Item> v;
    if (!Parse(json, "title", "source", "time", &v, error)) return false;
    SaveList(kNvs[kNews], json);
    std::lock_guard<std::mutex> lock(mutex_);
    news_ = v;
    dirty_[kNews] = true;
    version_++;
    return true;
}

void InfoApps::SetWeather(const WeatherData& data) {
    std::lock_guard<std::mutex> lock(mutex_);
    weather_ = data;
    dirty_[kWeather] = true;
    version_++;
}

WeatherData InfoApps::Weather() {
    std::lock_guard<std::mutex> lock(mutex_);
    return weather_;
}

std::vector<InfoApps::Item> InfoApps::TodayEvents() {
    std::string today = TodayIso();
    std::vector<Item> out;
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& e : events_) {
        if (e.c.empty() || e.c == today) out.push_back(e);
    }
    return out;
}

std::vector<InfoApps::Item> InfoApps::News() {
    std::lock_guard<std::mutex> lock(mutex_);
    return news_;
}

int InfoApps::NotesCount() {
    std::lock_guard<std::mutex> lock(mutex_);
    return (int)notes_.size();
}

bool InfoApps::WeatherSummary(std::string* title, std::string* text) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!weather_.ok) return false;
    *title = Deg(weather_.temp) + " · " + WeatherText(weather_.code);
    *text = weather_.place;
    return true;
}
