#include "info_apps.h"

#include "settings.h"

#include <cJSON.h>
#include <esp_log.h>
#include <material_symbols.h>

#include <cstdio>
#include <ctime>

#define TAG "InfoApps"

namespace {
constexpr uint32_t kBg = 0x0B1220;
constexpr uint32_t kTile = 0x1E2A44;
constexpr uint32_t kAccent = 0x5EEAD4;
constexpr uint32_t kText = 0xE8EEF6;
constexpr uint32_t kMuted = 0x9AA8BA;
constexpr int32_t kTopY = 52;      // below the status bar
constexpr int32_t kBodyY = 104;
constexpr int32_t kBottom = 44;    // home indicator
constexpr size_t kMaxItems = 12;
constexpr size_t kMaxField = 240;

const char* kIcons[] = {MATERIAL_SYMBOLS_DEVICE_THERMOSTAT, MATERIAL_SYMBOLS_CALENDAR_MONTH,
                        MATERIAL_SYMBOLS_EDIT_SQUARE, MATERIAL_SYMBOLS_NOTIFICATIONS};
const char* kNames[] = {"Thời tiết", "Lịch", "Ghi chú", "Tin tức"};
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

lv_obj_t* Label(lv_obj_t* parent, const std::string& text, uint32_t color, bool wrap) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    if (wrap) {
        lv_obj_set_width(l, lv_pct(100));
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    }
    lv_label_set_text(l, text.c_str());
    return l;
}

lv_obj_t* Card(lv_obj_t* parent) {
    lv_obj_t* c = Plain(parent);
    lv_obj_set_size(c, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(c, lv_color_hex(kTile), 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(c, 16, 0);
    lv_obj_set_style_pad_all(c, 12, 0);
    lv_obj_set_style_pad_row(c, 4, 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_remove_flag(c, LV_OBJ_FLAG_CLICKABLE);
    return c;
}

lv_obj_t* Row(lv_obj_t* parent) {
    lv_obj_t* r = Plain(parent);
    lv_obj_set_size(r, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(r, LV_OBJ_FLAG_CLICKABLE);
    return r;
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
}  // namespace

void InfoApps::Setup(lv_obj_t* screen, const lv_font_t* icon_font) {
    screen_ = screen;
    icon_font_ = icon_font;
    Load();
    for (int i = 0; i < kCount; i++) {
        lv_obj_t* root = Plain(screen_);
        lv_obj_set_style_bg_color(root, lv_color_hex(kBg), 0);
        lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
        lv_obj_add_flag(root, LV_OBJ_FLAG_HIDDEN);
        lv_obj_t* head = Plain(root);
        lv_obj_set_size(head, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(head, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(head, 10, 0);
        lv_obj_set_pos(head, 18, kTopY);
        lv_obj_t* icon = Label(head, kIcons[i], kAccent, false);
        if (icon_font_) lv_obj_set_style_text_font(icon, icon_font_, 0);
        title_[i] = Label(head, kNames[i], kText, false);
        lv_obj_t* body = Plain(root);
        lv_obj_add_flag(body, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_scroll_dir(body, LV_DIR_VER);
        lv_obj_set_scrollbar_mode(body, LV_SCROLLBAR_MODE_OFF);
        lv_obj_set_flex_flow(body, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_hor(body, 16, 0);
        lv_obj_set_style_pad_bottom(body, 12, 0);
        lv_obj_set_style_pad_row(body, 10, 0);
        root_[i] = root;
        body_[i] = body;
    }
    Layout();
}

void InfoApps::Layout() {
    int32_t w = LV_HOR_RES, h = LV_VER_RES;
    for (int i = 0; i < kCount; i++) {
        if (root_[i] == nullptr) continue;
        lv_obj_set_size(root_[i], w, h);
        lv_obj_set_pos(root_[i], 0, 0);
        lv_obj_set_size(body_[i], w, h - kBodyY - kBottom);
        lv_obj_set_pos(body_[i], 0, kBodyY);
    }
    std::lock_guard<std::mutex> lock(mutex_);
    for (bool& d : dirty_) d = true;   // the calendar grid depends on the width
}

void InfoApps::Show(int id) {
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
    WeatherData w;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        w = weather_;
    }
    lv_label_set_text(title_[kWeather], w.place.empty() ? "Thời tiết"
                                                        : ("Thời tiết · " + w.place).c_str());
    if (!w.ok) {
        lv_obj_t* c = Card(body);
        Label(c, "Đang tải thời tiết...", kMuted, true);
        return;
    }
    // big temperature + details
    lv_obj_t* top = Plain(body);
    lv_obj_set_size(top, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(top, 16, 0);
    lv_obj_t* box = Plain(top);
    lv_obj_set_size(box, 190, 120);
    lv_obj_t* big = Label(box, Deg(w.temp), kText, false);
    lv_obj_set_style_transform_scale(big, 640, 0);
    lv_obj_set_style_transform_pivot_x(big, lv_pct(50), 0);
    lv_obj_set_style_transform_pivot_y(big, lv_pct(50), 0);
    lv_obj_center(big);
    lv_obj_t* info = Plain(top);
    lv_obj_set_size(info, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(info, LV_FLEX_FLOW_COLUMN);
    Label(info, WeatherText(w.code), kText, false);
    Label(info, "Cao " + Deg(w.hi) + " · Thấp " + Deg(w.lo), kMuted, false);
    Label(info, "Độ ẩm " + std::to_string(w.humidity) + "%", kMuted, false);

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
            Label(col, std::to_string(w.hours[i].hour) + "h", kMuted, false);
            Label(col, Deg(w.hours[i].temp), kText, false);
        }
    }
    // next days
    for (auto& d : w.days) {
        lv_obj_t* c = Card(body);
        lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(c, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        Label(c, kWeekdays[d.wday % 7], kText, false);
        Label(c, WeatherText(d.code), kMuted, false);
        Label(c, Deg(d.hi) + "/" + Deg(d.lo), kText, false);
    }
    char buf[48] = "";
    if (w.fetched_at > 0) {
        time_t at = (time_t)w.fetched_at;
        struct tm t;
        localtime_r(&at, &t);
        snprintf(buf, sizeof(buf), "Cập nhật %02d:%02d · Open-Meteo", t.tm_hour, t.tm_min);
    }
    Label(body, buf, kMuted, true);
}

// ---------------------------------------------------------------- calendar
void InfoApps::BuildCalendar(lv_obj_t* body) {
    struct tm now;
    if (!Today(&now)) {
        lv_label_set_text(title_[kCalendar], "Lịch");
        lv_obj_t* c = Card(body);
        Label(c, "Chưa có giờ (chờ kết nối mạng).", kMuted, true);
        built_day_ = -1;
        return;
    }
    built_day_ = now.tm_yday;
    char title[40];
    snprintf(title, sizeof(title), "Tháng %d, %d", now.tm_mon + 1, now.tm_year + 1900);
    lv_label_set_text(title_[kCalendar], title);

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

    int32_t cell = (LV_HOR_RES - 32) / 7;
    if (cell > 64) cell = 64;
    lv_obj_t* grid = Plain(body);
    lv_obj_set_size(grid, cell * 7, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_remove_flag(grid, LV_OBJ_FLAG_CLICKABLE);
    static const char* kHead[] = {"T2", "T3", "T4", "T5", "T6", "T7", "CN"};
    auto add = [&](const char* text, uint32_t color, bool today) {
        lv_obj_t* c = Plain(grid);
        lv_obj_set_size(c, cell, 48);
        lv_obj_remove_flag(c, LV_OBJ_FLAG_CLICKABLE);
        if (today) {
            lv_obj_set_style_bg_color(c, lv_color_hex(kAccent), 0);
            lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
            lv_obj_set_style_radius(c, 14, 0);
        }
        lv_obj_t* l = Label(c, text, today ? 0x05070C : color, false);
        lv_obj_center(l);
    };
    for (auto* h : kHead) add(h, kMuted, false);
    for (int i = 0; i < offset; i++) add("", kText, false);
    for (int d = 1; d <= days; d++) add(std::to_string(d).c_str(), kText, d == now.tm_mday);

    char today[12];
    snprintf(today, sizeof(today), "%04d-%02d-%02d", now.tm_year + 1900, now.tm_mon + 1, now.tm_mday);
    std::vector<Item> events;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& e : events_) {
            if (e.c.empty() || e.c == today) events.push_back(e);
        }
    }
    Label(body, std::string("Hôm nay, ") + kWeekdays[now.tm_wday], kMuted, false);
    if (events.empty()) {
        lv_obj_t* c = Card(body);
        Label(c, "Không có lịch hẹn.", kMuted, true);
    }
    for (auto& e : events) {
        lv_obj_t* c = Card(body);
        lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(c, 12, 0);
        if (!e.a.empty()) Label(c, e.a, kAccent, false);
        lv_obj_t* t = Label(c, e.b, kText, false);
        lv_obj_set_flex_grow(t, 1);
        lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
    }
}

// ---------------------------------------------------------------- notes / news
void InfoApps::BuildList(lv_obj_t* body, const std::vector<Item>& items, bool news, const char* empty) {
    if (items.empty()) {
        lv_obj_t* c = Card(body);
        Label(c, empty, kMuted, true);
        return;
    }
    for (auto& it : items) {
        lv_obj_t* c = Card(body);
        Label(c, it.a, kText, true);
        std::string meta = it.b;
        if (news && !it.c.empty()) meta += (meta.empty() ? "" : " · ") + it.c;
        if (!meta.empty()) Label(c, meta, kMuted, true);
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

bool InfoApps::SetEvents(const std::string& json, std::string* error) {
    std::vector<Item> v;
    if (!Parse(json, "time", "title", "date", &v, error)) return false;
    SaveList(kNvs[kCalendar], json);
    std::lock_guard<std::mutex> lock(mutex_);
    events_ = v;
    dirty_[kCalendar] = true;
    return true;
}

bool InfoApps::SetNotes(const std::string& json, std::string* error) {
    std::vector<Item> v;
    if (!Parse(json, "text", "meta", nullptr, &v, error)) return false;
    SaveList(kNvs[kNotes], json);
    std::lock_guard<std::mutex> lock(mutex_);
    notes_ = v;
    dirty_[kNotes] = true;
    return true;
}

bool InfoApps::SetNews(const std::string& json, std::string* error) {
    std::vector<Item> v;
    if (!Parse(json, "title", "source", "time", &v, error)) return false;
    SaveList(kNvs[kNews], json);
    std::lock_guard<std::mutex> lock(mutex_);
    news_ = v;
    dirty_[kNews] = true;
    return true;
}

void InfoApps::SetWeather(const WeatherData& data) {
    std::lock_guard<std::mutex> lock(mutex_);
    weather_ = data;
    dirty_[kWeather] = true;
}

bool InfoApps::WeatherSummary(std::string* title, std::string* text) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!weather_.ok) return false;
    *title = Deg(weather_.temp) + " · " + WeatherText(weather_.code);
    *text = weather_.place;
    return true;
}
