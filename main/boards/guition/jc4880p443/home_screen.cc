#include "home_screen.h"

#include "application.h"
#include "assets/lang_config.h"

#include <cJSON.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <material_symbols.h>
#include <misc/cache/instance/lv_image_cache.h>

#include <cstdio>
#include <cstring>
#include <ctime>

#define TAG "HomeScreen"

namespace {
constexpr int32_t kTop = 44;   // below the status bar

const char* kWeekdays[] = {"Chủ Nhật", "Thứ Hai", "Thứ Ba", "Thứ Tư", "Thứ Năm", "Thứ Sáu", "Thứ Bảy"};
const char* kWeekdaysUpper[] = {"CHỦ NHẬT", "THỨ HAI", "THỨ BA", "THỨ TƯ", "THỨ NĂM", "THỨ SÁU", "THỨ BẢY"};
const char* kWeekdaysShort[] = {"CN", "T2", "T3", "T4", "T5", "T6", "T7"};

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
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    return o;
}

lv_obj_t* Full(lv_obj_t* parent, uint32_t color) {
    lv_obj_t* o = Plain(parent);
    lv_obj_set_size(o, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_pos(o, 0, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    return o;
}

lv_obj_t* Text(lv_obj_t* parent, const std::string& text, uint32_t color,
               const lv_font_t* font = nullptr) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    if (font) lv_obj_set_style_text_font(l, font, 0);
    lv_label_set_text(l, text.c_str());
    return l;
}

lv_obj_t* Wrap(lv_obj_t* l, int32_t width, lv_label_long_mode_t mode = LV_LABEL_LONG_WRAP) {
    lv_obj_set_width(l, width);
    lv_label_set_long_mode(l, mode);
    return l;
}

int64_t NowMs() { return esp_timer_get_time() / 1000; }

bool Now(struct tm* t) {
    time_t now = time(nullptr);
    localtime_r(&now, t);
    return t->tm_year + 1900 >= 2025;
}

std::string Deg(float v) {
    char buf[16];
    snprintf(buf, sizeof(buf), "%d°", (int)(v < 0 ? v - 0.5f : v + 0.5f));
    return buf;
}

void AnimY(lv_obj_t* obj, int32_t from, int32_t to, uint32_t ms) {
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
    lv_anim_set_exec_cb(&a, [](void* o, int32_t v) { lv_obj_set_y(static_cast<lv_obj_t*>(o), v); });
    lv_anim_start(&a);
}

// tile press: shrink a little (Metro "tilt") / dim (iOS)
void PressEffect(lv_obj_t* obj, int32_t w, int32_t h) {
    lv_obj_set_style_transform_pivot_x(obj, w / 2, 0);
    lv_obj_set_style_transform_pivot_y(obj, h / 2, 0);
    lv_obj_set_style_transform_scale(obj, 236, LV_STATE_PRESSED);
}

uint32_t MetroColor(int app, uint32_t accent) {
    switch (app) {
        case 1: return 0x1E7FD8;   // weather
        case 2: return 0x8A3AB9;   // calendar
        case 3: return 0xE3A21A;   // timer
        case 4: return 0xD18A00;   // notes
        case 5: return 0xC1272D;   // news
        case 6: return 0x2D7D46;   // photo
        case 7: return 0x4A4A4A;   // settings
        case 8: return 0x647687;   // server info
        default: return accent;    // assistant
    }
}

uint32_t IosColor(int app) {
    switch (app) {
        case 1: return 0x2F7DD1;
        case 2: return 0xFFFFFF;
        case 3: return 0xFF9500;
        case 4: return 0xFFCC00;
        case 5: return 0xFF3B30;
        case 6: return 0xAF52DE;
        case 7: return 0x8E8E93;
        default: return 0x11B8A6;
    }
}

const char* AppIcon(int app) {
    switch (app) {
        case 1: return MATERIAL_SYMBOLS_DEVICE_THERMOSTAT;
        case 2: return MATERIAL_SYMBOLS_CALENDAR_MONTH;
        case 3: return MATERIAL_SYMBOLS_ALARM;
        case 4: return MATERIAL_SYMBOLS_EDIT_SQUARE;
        case 5: return MATERIAL_SYMBOLS_NOTIFICATIONS;
        case 6: return MATERIAL_SYMBOLS_IMAGE;
        case 7: return MATERIAL_SYMBOLS_SETTINGS;
        case 8: return MATERIAL_SYMBOLS_INFO;
        default: return MATERIAL_SYMBOLS_ROBOT_2;
    }
}

const char* AppName(int app) {
    switch (app) {
        case 1: return "Thời tiết";
        case 2: return "Lịch";
        case 3: return "Hẹn giờ";
        case 4: return "Ghi chú";
        case 5: return "Tin tức";
        case 6: return "Khung ảnh";
        case 7: return "Cài đặt";
        case 8: return "Thông tin";
        default: return "Trợ lý";
    }
}
}  // namespace

// ================================================================ setup
void HomeScreen::Setup(lv_obj_t* screen, const lv_font_t* icon_font, Callbacks cb) {
    screen_ = screen;
    icon_font_ = icon_font;
    cb_ = std::move(cb);
    apps_.Setup(screen_, icon_font_);
    skin_key_ = SkinKey();
    BuildAll();
}

void HomeScreen::BuildAll() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        built_with_info_ = !widgets_.empty();
    }
    BuildFrame();
    BuildTimer();
    if (CurrentSkin().ios) BuildIos();
    else BuildMetro();
    BuildLock();
    ApplyWallpaper();
    data_key_ = 0;
    Refresh(true);
}

void HomeScreen::DestroyAll() {
    for (lv_obj_t** o : {&lock_, &home_, &timer_, &frame_}) {
        if (*o != nullptr) {
            lv_obj_delete(*o);
            *o = nullptr;
        }
    }
    tiles_.clear();
    wall_imgs_.clear();
    lock_time_ = lock_day_ = lock_date_ = lock_info_ = nullptr;
    frame_img_ = frame_clock_ = nullptr;
    timer_label_ = timer_start_label_ = nullptr;
    lock_sig_.clear();
    flip_index_ = 0;
}

void HomeScreen::SetLandscape(bool on) {
    landscape_ = on;
    if (screen_ == nullptr || frame_ == nullptr) return;
    Mode m = mode_;
    int id = info_id_;
    DestroyAll();
    BuildAll();
    apps_.Layout();
    if (enabled_) Show(m, id);
}

lv_obj_t* HomeScreen::AddWallImage(lv_obj_t* parent) {
    lv_obj_t* img = lv_image_create(parent);
    lv_obj_remove_flag(img, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(img, 0, 0);
    wall_imgs_.push_back(img);
    return img;
}

// ================================================================ lock screen
void HomeScreen::BuildLock() {
    const Skin& sk = CurrentSkin();
    int32_t w = LV_HOR_RES, h = LV_VER_RES;
    lock_ = Full(screen_, sk.ios ? 0x1E2A44 : 0x0F3A47);
    lv_obj_add_flag(lock_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(lock_, OnLockDrag, LV_EVENT_ALL, this);
    lv_obj_t* img = AddWallImage(lock_);
    lv_obj_set_size(img, w, h);
    lv_obj_t* dim = Plain(lock_);
    lv_obj_set_size(dim, w, h);
    lv_obj_set_style_bg_color(dim, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(dim, LV_OPA_30, 0);

    if (sk.ios) {
        lv_obj_t* lk = Text(lock_, MATERIAL_SYMBOLS_LOCK, 0xFFFFFF, icon_font_);
        lv_obj_align(lk, LV_ALIGN_TOP_MID, 0, 54);
        lock_day_ = Text(lock_, "", 0xFFFFFF);
        lv_obj_align(lock_day_, LV_ALIGN_TOP_MID, 0, 96);
        lock_time_ = Text(lock_, "--:--", 0xFFFFFF, sk.big);
        lv_obj_align(lock_time_, LV_ALIGN_TOP_MID, 0, 132);
        lock_info_ = Plain(lock_);
        lv_obj_set_size(lock_info_, w - 32, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(lock_info_, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(lock_info_, 10, 0);
        lv_obj_set_pos(lock_info_, 16, landscape_ ? 250 : 270);
        lv_obj_t* hint = Text(lock_, "Vuốt lên để mở", 0xFFFFFF, sk.small);
        lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -24);
    } else {
        lv_obj_t* col = Plain(lock_);
        lv_obj_set_size(col, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
        lock_time_ = Text(col, "--:--", 0xFFFFFF, sk.big);
        lock_day_ = Text(col, "", 0xFFFFFF, sk.title);
        lock_date_ = Text(col, "", 0xFFFFFF, sk.title);
        lock_info_ = Wrap(Text(col, "", 0xFFFFFF, sk.small), w - 48);
        lv_obj_set_style_pad_top(lock_info_, 12, 0);
        lv_obj_align(col, LV_ALIGN_BOTTOM_LEFT, 22, -64);
        lv_obj_t* hint = Text(lock_, "vuốt lên để mở", 0xFFFFFF, sk.small);
        lv_obj_set_style_text_opa(hint, LV_OPA_70, 0);
        lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -18);
    }
}

void HomeScreen::RefreshLock() {
    if (lock_ == nullptr) return;
    const Skin& sk = CurrentSkin();
    struct tm t;
    bool ok = Now(&t);
    char buf[64];
    if (ok) snprintf(buf, sizeof(buf), "%02d:%02d", t.tm_hour, t.tm_min);
    else snprintf(buf, sizeof(buf), "--:--");
    lv_label_set_text(lock_time_, buf);
    std::vector<InfoApps::Item> events = apps_.TodayEvents();
    std::vector<Note> notes = cb_.notifications ? cb_.notifications() : std::vector<Note>();
    if (sk.ios) {
        if (ok) snprintf(buf, sizeof(buf), "%s, %d tháng %d", kWeekdays[t.tm_wday], t.tm_mday, t.tm_mon + 1);
        else buf[0] = '\0';
        lv_label_set_text(lock_day_, buf);
        lv_obj_align(lock_day_, LV_ALIGN_TOP_MID, 0, 96);
        lv_obj_align(lock_time_, LV_ALIGN_TOP_MID, 0, 132);
        // cards: notifications, then the next appointment
        std::vector<Note> cards;
        for (size_t i = 0; i < notes.size() && i < 2; i++) cards.push_back(notes[i]);
        if (!events.empty()) cards.push_back({"Lịch · " + events[0].a, events[0].b});
        std::string sig;
        for (auto& c : cards) sig += c.title + "\x1f" + c.text + "\x1e";
        if (sig == lock_sig_) return;
        lock_sig_ = sig;
        lv_obj_clean(lock_info_);
        for (auto& c : cards) {
            lv_obj_t* card = Plain(lock_info_);
            lv_obj_set_size(card, lv_pct(100), LV_SIZE_CONTENT);
            lv_obj_set_style_bg_color(card, lv_color_white(), 0);
            lv_obj_set_style_bg_opa(card, LV_OPA_20, 0);
            lv_obj_set_style_radius(card, 20, 0);
            lv_obj_set_style_pad_all(card, 12, 0);
            lv_obj_set_flex_flow(card, LV_FLEX_FLOW_COLUMN);
            Wrap(Text(card, c.title, 0xFFFFFF, sk.small), lv_pct(100), LV_LABEL_LONG_DOT);
            if (!c.text.empty()) {
                lv_obj_t* l = Wrap(Text(card, c.text, 0xFFFFFF, sk.small), lv_pct(100));
                lv_obj_set_style_text_opa(l, LV_OPA_80, 0);
            }
        }
    } else {
        lv_label_set_text(lock_day_, ok ? kWeekdays[t.tm_wday] : "");
        if (ok) snprintf(buf, sizeof(buf), "%d tháng %d", t.tm_mday, t.tm_mon + 1);
        else buf[0] = '\0';
        lv_label_set_text(lock_date_, buf);
        std::string info;
        if (!events.empty()) info = events[0].a + "  " + events[0].b;
        if (!notes.empty()) {
            if (!info.empty()) info += "\n";
            info += std::to_string(notes.size()) + " thông báo · " + notes[0].title;
        }
        lv_label_set_text(lock_info_, info.c_str());
    }
}

void HomeScreen::OnLockDrag(lv_event_t* e) {
    auto* self = static_cast<HomeScreen*>(lv_event_get_user_data(e));
    lv_event_code_t code = lv_event_get_code(e);
    lv_point_t p = {0, 0};
    if (lv_indev_t* in = lv_indev_active()) lv_indev_get_point(in, &p);
    lv_obj_t* lock = self->lock_;
    if (code == LV_EVENT_PRESSED) {
        lv_anim_delete(lock, nullptr);
        self->lock_press_y_ = p.y;
        // The start screen slides in from under the lock, not the assistant's face.
        if (self->home_ != nullptr) {
            lv_obj_remove_flag(self->home_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(self->home_);
            lv_obj_move_foreground(lock);
        }
    } else if (code == LV_EVENT_PRESSING) {
        int32_t dy = p.y - self->lock_press_y_;
        lv_obj_set_y(lock, dy < 0 ? dy : 0);
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        int32_t y = lv_obj_get_y(lock);
        self->unlocking_ = y < -(int32_t)LV_VER_RES / 6;
        int32_t target = self->unlocking_ ? -(int32_t)LV_VER_RES : 0;
        if (y == target) return;
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, lock);
        lv_anim_set_user_data(&a, self);
        lv_anim_set_values(&a, y, target);
        lv_anim_set_duration(&a, 220);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
        lv_anim_set_exec_cb(&a, [](void* o, int32_t v) { lv_obj_set_y(static_cast<lv_obj_t*>(o), v); });
        lv_anim_set_completed_cb(&a, [](lv_anim_t* anim) {
            auto* hs = static_cast<HomeScreen*>(lv_anim_get_user_data(anim));
            if (hs->unlocking_) {
                hs->unlocking_ = false;
                ESP_LOGI(TAG, "unlocked");
                hs->Show(Mode::kHome);
            }
        });
        lv_anim_start(&a);
    }
}

// ================================================================ Windows Phone start screen
void HomeScreen::BuildMetro() {
    const Skin& sk = CurrentSkin();
    int32_t w = LV_HOR_RES, h = LV_VER_RES;
    home_ = Full(screen_, 0x000000);
    // Windows Phone 8.1: the wallpaper stays put behind see-through tiles
    lv_obj_t* img = AddWallImage(home_);
    lv_obj_set_size(img, w, h);
    lv_obj_t* dim = Plain(home_);
    lv_obj_set_size(dim, w, h);
    lv_obj_set_style_bg_color(dim, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(dim, LV_OPA_20, 0);
    lv_obj_t* sc = Plain(home_);
    lv_obj_set_pos(sc, 0, kTop);
    lv_obj_set_size(sc, w, h - kTop);
    lv_obj_add_flag(sc, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(sc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(sc, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(sc, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_style_pad_bottom(sc, 48, 0);

    struct Spec { int app, cw, ch; };
    std::vector<Spec> specs = {{kAppAssistant, 2, 2}, {kAppWeather, 2, 2}, {kAppCalendar, 4, 2}};
    if (built_with_info_) specs.push_back({kAppInfo, 4, 2});
    specs.push_back({kAppNews, 2, 2});
    specs.push_back({kAppPhoto, 2, 2});
    specs.push_back({kAppTimer, 1, 1});
    specs.push_back({kAppNotes, 1, 1});
    specs.push_back({kAppSettings, 1, 1});

    int cols = landscape_ ? 8 : 4;
    int32_t m = 12, g = 8;
    int32_t u = (w - 2 * m - (cols - 1) * g) / cols;
    std::vector<std::vector<char>> occ;
    auto fits = [&](int r, int c, int cw, int ch) {
        while ((int)occ.size() < r + ch) occ.push_back(std::vector<char>(cols, 0));
        for (int y = r; y < r + ch; y++)
            for (int x = c; x < c + cw; x++)
                if (occ[y][x]) return false;
        return true;
    };
    for (auto& s : specs) {
        int cw = s.cw > cols ? cols : s.cw;
        int row = 0, col = 0;
        bool placed = false;
        for (int r = 0; !placed; r++) {
            for (int c = 0; c + cw <= cols; c++) {
                if (fits(r, c, cw, s.ch)) {
                    row = r;
                    col = c;
                    placed = true;
                    break;
                }
            }
        }
        for (int y = row; y < row + s.ch; y++)
            for (int x = col; x < col + cw; x++) occ[y][x] = 1;

        Tile t;
        t.app = s.app;
        t.w = cw * u + (cw - 1) * g;
        t.h = s.ch * u + (s.ch - 1) * g;
        t.obj = lv_obj_create(sc);
        lv_obj_set_size(t.obj, t.w, t.h);
        lv_obj_set_pos(t.obj, m + col * (u + g), 6 + row * (u + g));
        lv_obj_set_style_radius(t.obj, 0, 0);
        lv_obj_set_style_border_width(t.obj, 0, 0);
        lv_obj_set_style_pad_all(t.obj, 0, 0);
        lv_obj_set_style_bg_color(t.obj, lv_color_hex(MetroColor(s.app, sk.accent)), 0);
        lv_obj_set_style_bg_opa(t.obj, LV_OPA_COVER, 0);
        lv_obj_remove_flag(t.obj, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_user_data(t.obj, (void*)(intptr_t)s.app);
        lv_obj_add_event_cb(t.obj, OnAppClick, LV_EVENT_CLICKED, this);
        PressEffect(t.obj, t.w, t.h);
        if (s.app == kAppPhoto) {
            lv_obj_t* img = AddWallImage(t.obj);
            lv_obj_set_size(img, t.w, t.h);
            lv_image_set_inner_align(img, LV_IMAGE_ALIGN_COVER);
        }
        for (int i = 0; i < 2; i++) {
            t.faces[i] = Plain(t.obj);
            lv_obj_set_size(t.faces[i], t.w, t.h);
            lv_obj_set_pos(t.faces[i], 0, i == 0 ? 0 : t.h);
        }
        tiles_.push_back(t);
    }
}

// ================================================================ iPhone home screen
lv_obj_t* HomeScreen::IosIcon(lv_obj_t* parent, int app, int size, bool label) {
    const Skin& sk = CurrentSkin();
    int32_t cw = size + 24, ch = size + (label ? 30 : 0);
    lv_obj_t* cell = Plain(parent);
    lv_obj_set_size(cell, cw, ch);
    lv_obj_add_flag(cell, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_user_data(cell, (void*)(intptr_t)app);
    lv_obj_add_event_cb(cell, OnAppClick, LV_EVENT_CLICKED, this);
    PressEffect(cell, cw, ch);
    lv_obj_t* box = Plain(cell);
    lv_obj_set_size(box, size, size);
    lv_obj_align(box, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_radius(box, size * 23 / 100, 0);
    lv_obj_set_style_bg_color(box, lv_color_hex(IosColor(app)), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    if (app == kAppCalendar) {
        struct tm t;
        bool ok = Now(&t);
        lv_obj_t* d = Text(box, ok ? kWeekdaysShort[t.tm_wday] : "", 0xFF3B30, sk.small);
        lv_obj_align(d, LV_ALIGN_TOP_MID, 0, 6);
        lv_obj_t* n = Text(box, ok ? std::to_string(t.tm_mday) : "", 0x1C1C1E);
        lv_obj_align(n, LV_ALIGN_CENTER, 0, 10);
    } else {
        lv_obj_t* ic = Text(box, AppIcon(app), app == kAppNotes ? 0x1C1C1E : 0xFFFFFF, icon_font_);
        lv_obj_center(ic);
    }
    if (label) {
        lv_obj_t* l = Text(cell, AppName(app), 0xFFFFFF, sk.small);
        lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, 0);
    }
    return cell;
}

void HomeScreen::BuildIos() {
    int32_t w = LV_HOR_RES, h = LV_VER_RES;
    home_ = Full(screen_, 0x24324F);
    lv_obj_t* img = AddWallImage(home_);
    lv_obj_set_size(img, w, h);
    lv_obj_t* dim = Plain(home_);
    lv_obj_set_size(dim, w, h);
    lv_obj_set_style_bg_color(dim, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(dim, LV_OPA_20, 0);

    int32_t dock_h = 116;
    lv_obj_t* sc = Plain(home_);
    lv_obj_set_pos(sc, 0, kTop);
    lv_obj_set_size(sc, w, h - kTop - dock_h - 20);
    lv_obj_add_flag(sc, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(sc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(sc, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(sc, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_flex_flow(sc, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_hor(sc, 16, 0);
    lv_obj_set_style_pad_top(sc, 8, 0);
    lv_obj_set_style_pad_row(sc, 16, 0);

    // widgets: weather + calendar (and the server's cards)
    lv_obj_t* row = Plain(sc);
    lv_obj_set_size(row, w - 32, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    int32_t ww = (w - 32 - 16) / 2, wh = landscape_ ? 170 : 196;
    auto widget = [&](lv_obj_t* parent, int app, int32_t tw, int32_t th, uint32_t color, lv_opa_t opa) {
        Tile t;
        t.app = app;
        t.w = tw;
        t.h = th;
        t.obj = lv_obj_create(parent);
        lv_obj_set_size(t.obj, tw, th);
        lv_obj_set_style_radius(t.obj, 26, 0);
        lv_obj_set_style_border_width(t.obj, 0, 0);
        lv_obj_set_style_pad_all(t.obj, 0, 0);
        lv_obj_set_style_bg_color(t.obj, lv_color_hex(color), 0);
        lv_obj_set_style_bg_opa(t.obj, opa, 0);
        lv_obj_set_style_clip_corner(t.obj, true, 0);
        lv_obj_remove_flag(t.obj, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_user_data(t.obj, (void*)(intptr_t)app);
        lv_obj_add_event_cb(t.obj, OnAppClick, LV_EVENT_CLICKED, this);
        PressEffect(t.obj, tw, th);
        for (int i = 0; i < 2; i++) {
            t.faces[i] = Plain(t.obj);
            lv_obj_set_size(t.faces[i], tw, th);
            lv_obj_set_pos(t.faces[i], 0, i == 0 ? 0 : th);
        }
        tiles_.push_back(t);
    };
    widget(row, kAppWeather, ww, wh, IosColor(kAppWeather), LV_OPA_COVER);
    widget(row, kAppCalendar, ww, wh, 0xFFFFFF, LV_OPA_COVER);
    if (built_with_info_) widget(sc, kAppInfo, w - 32, 116, 0xFFFFFF, LV_OPA_20);

    // apps
    lv_obj_t* grid = Plain(sc);
    lv_obj_set_size(grid, w - 32, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_SPACE_AROUND, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(grid, 14, 0);
    for (int app : {kAppWeather, kAppCalendar, kAppNotes, kAppNews}) IosIcon(grid, app, 80, true);

    // dock
    lv_obj_t* dock = Plain(home_);
    lv_obj_set_size(dock, w - 24, dock_h);
    lv_obj_align(dock, LV_ALIGN_BOTTOM_MID, 0, -12);
    lv_obj_set_style_radius(dock, 36, 0);
    lv_obj_set_style_bg_color(dock, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(dock, LV_OPA_20, 0);
    lv_obj_set_flex_flow(dock, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(dock, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    for (int app : {kAppAssistant, kAppTimer, kAppPhoto, kAppSettings}) IosIcon(dock, app, 80, false);
}

// ================================================================ tile / widget content
int HomeScreen::Pages(int app) {
    switch (app) {
        case kAppWeather: return apps_.Weather().ok ? 2 : 1;
        case kAppCalendar: return CurrentSkin().ios ? 1 : (apps_.TodayEvents().size() >= 2 ? 2 : 1);
        case kAppNews: {
            size_t n = apps_.News().size();
            return n > 4 ? 4 : (n < 1 ? 1 : (int)n);
        }
        case kAppInfo: {
            std::lock_guard<std::mutex> lock(mutex_);
            return widgets_.empty() ? 1 : (int)widgets_.size();
        }
        default: return 1;
    }
}

void HomeScreen::FillFace(Tile& t, lv_obj_t* face, int page) {
    const Skin& sk = CurrentSkin();
    lv_obj_clean(face);
    const uint32_t white = 0xFFFFFF;
    auto name = [&](const char* text) {
        lv_obj_t* l = Text(face, text, white, sk.small);
        lv_obj_align(l, LV_ALIGN_BOTTOM_LEFT, 10, -6);
    };
    auto center_icon = [&](int app) {
        lv_obj_t* l = Text(face, AppIcon(app), white, icon_font_);
        lv_obj_align(l, LV_ALIGN_CENTER, 0, t.h > 150 ? -10 : 0);
    };
    struct tm now;
    bool clock_ok = Now(&now);

    switch (t.app) {
        case kAppAssistant:
            center_icon(t.app);
            name("Trợ lý");
            break;
        case kAppWeather: {
            WeatherData w = apps_.Weather();
            if (!w.ok) {
                center_icon(t.app);
                name("Thời tiết");
                break;
            }
            if (sk.ios) {
                lv_obj_align(Text(face, w.place, white, sk.small), LV_ALIGN_TOP_LEFT, 16, 14);
                lv_obj_align(Text(face, Deg(w.temp), white, sk.big), LV_ALIGN_TOP_LEFT, 10, 30);
                lv_obj_align(Text(face, WeatherText(w.code), white, sk.small), LV_ALIGN_BOTTOM_LEFT, 16, -36);
                lv_obj_align(Text(face, "C:" + Deg(w.hi) + "  T:" + Deg(w.lo), white, sk.small),
                             LV_ALIGN_BOTTOM_LEFT, 16, -14);
            } else if (page == 0) {
                lv_obj_align(Text(face, Deg(w.temp), white, sk.big), LV_ALIGN_TOP_LEFT, 8, 0);
                lv_obj_align(Wrap(Text(face, WeatherText(w.code), white), t.w - 20, LV_LABEL_LONG_DOT),
                             LV_ALIGN_BOTTOM_LEFT, 10, -30);
                lv_obj_align(Text(face, "C " + Deg(w.hi) + " · T " + Deg(w.lo), white, sk.small),
                             LV_ALIGN_BOTTOM_LEFT, 10, -8);
            } else {
                lv_obj_align(Wrap(Text(face, w.place, white), t.w - 20, LV_LABEL_LONG_DOT),
                             LV_ALIGN_TOP_LEFT, 10, 8);
                int32_t y = 52;
                for (size_t i = 0; i < w.days.size() && i < 3; i++) {
                    char buf[48];
                    snprintf(buf, sizeof(buf), "%s  %s/%s", kWeekdaysShort[w.days[i].wday % 7],
                             Deg(w.days[i].hi).c_str(), Deg(w.days[i].lo).c_str());
                    lv_obj_set_pos(Text(face, buf, white, sk.small), 10, y);
                    y += 24;
                }
                name("Thời tiết");
            }
            break;
        }
        case kAppCalendar: {
            std::vector<InfoApps::Item> ev = apps_.TodayEvents();
            if (sk.ios) {
                lv_obj_align(Text(face, clock_ok ? kWeekdaysUpper[now.tm_wday] : "", 0xFF3B30, sk.small),
                             LV_ALIGN_TOP_LEFT, 16, 14);
                lv_obj_align(Text(face, clock_ok ? std::to_string(now.tm_mday) : "", 0x1C1C1E, sk.big),
                             LV_ALIGN_TOP_LEFT, 10, 30);
                std::string line = ev.empty() ? std::string("Không có lịch hẹn") : ev[0].a + " " + ev[0].b;
                lv_obj_align(Wrap(Text(face, line, 0x3A3A3C, sk.small), t.w - 32, LV_LABEL_LONG_DOT),
                             LV_ALIGN_BOTTOM_LEFT, 16, -16);
                break;
            }
            if (page == 0) {
                lv_obj_align(Text(face, clock_ok ? std::to_string(now.tm_mday) : "", white, sk.big),
                             LV_ALIGN_TOP_LEFT, 10, 0);
                lv_obj_t* col = Plain(face);
                lv_obj_set_size(col, t.w - 150, LV_SIZE_CONTENT);
                lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
                lv_obj_set_pos(col, 140, 14);
                Text(col, clock_ok ? kWeekdays[now.tm_wday] : "", white);
                if (ev.empty()) {
                    Text(col, "Không có lịch hẹn", white, sk.small);
                } else {
                    Wrap(Text(col, ev[0].a + "  " + ev[0].b, white, sk.small), t.w - 150);
                }
            } else {
                int32_t y = 10;
                for (size_t i = 1; i < ev.size() && i < 4; i++) {
                    lv_obj_t* l = Wrap(Text(face, ev[i].a + "  " + ev[i].b, white, sk.small), t.w - 20,
                                       LV_LABEL_LONG_DOT);
                    lv_obj_set_pos(l, 10, y);
                    y += 26;
                }
            }
            name("Lịch");
            break;
        }
        case kAppNews: {
            std::vector<InfoApps::Item> news = apps_.News();
            if (news.empty()) {
                center_icon(t.app);
            } else {
                const InfoApps::Item& it = news[page % news.size()];
                lv_obj_t* l = Wrap(Text(face, it.a, white), t.w - 20);
                lv_obj_set_height(l, t.h - 64);
                lv_obj_set_pos(l, 10, 8);
                if (!it.b.empty()) {
                    lv_obj_t* src = Text(face, it.b, white, sk.small);
                    lv_obj_set_style_text_opa(src, LV_OPA_80, 0);
                    lv_obj_align(src, LV_ALIGN_BOTTOM_LEFT, 10, -30);
                }
            }
            name("Tin tức");
            break;
        }
        case kAppPhoto:
            if (fit_ == nullptr) center_icon(t.app);
            name("Khung ảnh");
            break;
        case kAppTimer: {
            if (timer_end_ms_ != 0) {
                int left = (int)((timer_end_ms_ - NowMs() + 999) / 1000);
                if (left < 0) left = 0;
                char buf[16];
                snprintf(buf, sizeof(buf), "%02d:%02d", left / 60, left % 60);
                lv_obj_center(Text(face, buf, white));
            } else {
                center_icon(t.app);
            }
            break;
        }
        case kAppNotes: {
            center_icon(t.app);
            int n = apps_.NotesCount();
            if (n > 0) lv_obj_align(Text(face, std::to_string(n), white, sk.small), LV_ALIGN_BOTTOM_RIGHT, -8, -4);
            break;
        }
        case kAppSettings:
            center_icon(t.app);
            break;
        case kAppInfo: {
            Widget wd;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (widgets_.empty()) break;
                wd = widgets_[page % widgets_.size()];
            }
            lv_obj_align(Text(face, IconFor(wd.icon), white, icon_font_), LV_ALIGN_TOP_LEFT, 12, 12);
            lv_obj_t* col = Plain(face);
            lv_obj_set_size(col, t.w - 70, LV_SIZE_CONTENT);
            lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
            lv_obj_set_pos(col, 58, 10);
            if (!wd.title.empty()) Wrap(Text(col, wd.title, white), t.w - 70, LV_LABEL_LONG_DOT);
            if (!wd.text.empty()) {
                lv_obj_t* l = Wrap(Text(col, wd.text, white, sk.small), t.w - 70);
                lv_obj_set_style_text_opa(l, LV_OPA_80, 0);
            }
            if (!sk.ios) name("Thông tin");
            break;
        }
        default:
            break;
    }
}

void HomeScreen::FlipNext() {
    if (tiles_.empty()) return;
    for (size_t n = 0; n < tiles_.size(); n++) {
        flip_index_ = (flip_index_ + 1) % (int)tiles_.size();
        Tile& t = tiles_[flip_index_];
        int pages = Pages(t.app);
        if (pages < 2) continue;
        lv_obj_t* a = t.faces[t.cur];
        lv_obj_t* b = t.faces[1 - t.cur];
        t.page = (t.page + 1) % pages;
        FillFace(t, b, t.page);
        lv_obj_set_y(b, t.h);
        AnimY(a, 0, -t.h, 450);
        AnimY(b, t.h, 0, 450);
        t.cur = 1 - t.cur;
        return;
    }
}

void HomeScreen::Refresh(bool force) {
    RefreshLock();
    for (auto& t : tiles_) {
        int pages = Pages(t.app);
        if (t.page >= pages) t.page = 0;
        FillFace(t, t.faces[t.cur], t.page);
    }
    if (frame_clock_ != nullptr) {
        struct tm t;
        char buf[8] = "";
        if (Now(&t)) snprintf(buf, sizeof(buf), "%02d:%02d", t.tm_hour % 100, t.tm_min % 100);
        lv_label_set_text(frame_clock_, buf);
    }
}

// ================================================================ apps
void HomeScreen::BuildFrame() {
    int32_t w = LV_HOR_RES, h = LV_VER_RES;
    frame_ = Full(screen_, 0x000000);
    lv_obj_add_flag(frame_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(frame_, OnFrameClick, LV_EVENT_CLICKED, this);
    frame_img_ = AddWallImage(frame_);
    lv_obj_set_size(frame_img_, w, h);
    frame_clock_ = Text(frame_, "", 0xFFFFFF);
    lv_obj_set_style_bg_color(frame_clock_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(frame_clock_, LV_OPA_50, 0);
    lv_obj_set_style_radius(frame_clock_, 14, 0);
    lv_obj_set_style_pad_hor(frame_clock_, 14, 0);
    lv_obj_set_style_pad_ver(frame_clock_, 4, 0);
    lv_obj_align(frame_clock_, LV_ALIGN_BOTTOM_RIGHT, -16, -16);
}

void HomeScreen::BuildTimer() {
    const Skin& sk = CurrentSkin();
    int32_t w = LV_HOR_RES;
    timer_ = Full(screen_, sk.app_bg);
    if (sk.ios) {
        lv_obj_set_pos(Text(timer_, "Hẹn giờ", sk.app_text), 20, 52);
    } else {
        lv_obj_set_pos(Text(timer_, "HẸN GIỜ", sk.app_muted, sk.small), 20, 52);
        lv_obj_set_pos(Text(timer_, "hẹn giờ", sk.app_text, sk.title), 16, 72);
    }
    timer_label_ = Text(timer_, "00:00", sk.app_text, sk.big);
    lv_obj_align(timer_label_, LV_ALIGN_CENTER, 0, landscape_ ? -70 : -100);
    timer_shown_ = -1;
    auto row = [&](int32_t y) {
        lv_obj_t* r = Plain(timer_);
        lv_obj_set_size(r, w - 24, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW_WRAP);
        lv_obj_set_flex_align(r, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(r, 12, 0);
        lv_obj_set_style_pad_row(r, 12, 0);
        lv_obj_align(r, LV_ALIGN_CENTER, 0, y);
        return r;
    };
    auto button = [&](lv_obj_t* parent, const char* text, int id, bool primary) {
        lv_obj_t* b = lv_button_create(parent);
        lv_obj_set_height(b, 64);
        lv_obj_set_style_pad_hor(b, 24, 0);
        lv_obj_set_style_shadow_width(b, 0, 0);
        uint32_t fg;
        if (sk.ios) {
            lv_obj_set_style_radius(b, 32, 0);
            lv_obj_set_style_bg_color(b, lv_color_hex(primary ? 0x34C759 : 0xE5E5EA), 0);
            fg = primary ? 0xFFFFFF : 0x1C1C1E;
        } else {
            lv_obj_set_style_radius(b, 0, 0);
            lv_obj_set_style_bg_color(b, lv_color_hex(sk.accent), 0);
            lv_obj_set_style_bg_opa(b, primary ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
            lv_obj_set_style_border_width(b, primary ? 0 : 3, 0);
            lv_obj_set_style_border_color(b, lv_color_white(), 0);
            fg = 0xFFFFFF;
        }
        lv_obj_set_user_data(b, (void*)(intptr_t)id);
        lv_obj_add_event_cb(b, OnTimerButton, LV_EVENT_CLICKED, this);
        lv_obj_t* l = Text(b, text, fg);
        lv_obj_center(l);
        return l;
    };
    lv_obj_t* r1 = row(landscape_ ? 40 : 40);
    button(r1, "+1 phút", 1, false);
    button(r1, "+5 phút", 5, false);
    button(r1, "Pomodoro 25", 25, false);
    lv_obj_t* r2 = row(landscape_ ? 130 : 150);
    timer_start_label_ = button(r2, timer_end_ms_ != 0 ? "Tạm dừng" : (timer_left_s_ > 0 ? "Tiếp tục" : "Bắt đầu"), 100, true);
    button(r2, "Đặt lại", 101, false);
}

void HomeScreen::Show(Mode mode, int info_id) {
    Mode prev = mode_;
    mode_ = mode;
    info_id_ = mode == Mode::kInfo ? info_id : -1;
    auto vis = [](lv_obj_t* o, bool on) {
        if (o == nullptr) return;
        if (on) {
            lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(o);
        } else {
            lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
        }
    };
    if (lock_ != nullptr) {
        lv_anim_delete(lock_, nullptr);
        lv_obj_set_y(lock_, 0);
    }
    vis(home_, mode == Mode::kHome);
    vis(frame_, mode == Mode::kFrame);
    vis(timer_, mode == Mode::kTimer);
    apps_.Show(info_id_);
    vis(lock_, mode == Mode::kLock);
    // An app opened from the start screen fades in over it. The start screen stays under
    // the app until the fade is over: hidden at once, the assistant's face (the screen
    // behind everything) would show through for a moment.
    if (prev == Mode::kHome && mode != Mode::kHome && home_ != nullptr) {
        lv_obj_t* in = mode == Mode::kFrame ? frame_ : mode == Mode::kTimer ? timer_
                     : mode == Mode::kInfo ? apps_.Root(info_id_) : nullptr;
        if (in != nullptr) {
            lv_obj_remove_flag(home_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_fade_in(in, 160, 0);
            lv_timer_t* t = lv_timer_create([](lv_timer_t* timer) {
                auto* hs = static_cast<HomeScreen*>(lv_timer_get_user_data(timer));
                if (hs->mode_ != Mode::kHome && hs->home_ != nullptr) lv_obj_add_flag(hs->home_, LV_OBJ_FLAG_HIDDEN);
            }, 200, this);
            lv_timer_set_repeat_count(t, 1);
        }
    }
    covering_ = mode != Mode::kAssistant;
    if (mode == Mode::kLock) RefreshLock();
    last_minute_ = -1;
}

void HomeScreen::OpenApp(int app) {
    ESP_LOGI(TAG, "app %s", AppName(app));
    switch (app) {
        case kAppAssistant: OpenAssistant(); break;
        case kAppWeather: Show(Mode::kInfo, InfoApps::kWeather); break;
        case kAppCalendar: Show(Mode::kInfo, InfoApps::kCalendar); break;
        case kAppNotes: Show(Mode::kInfo, InfoApps::kNotes); break;
        case kAppNews: Show(Mode::kInfo, InfoApps::kNews); break;
        case kAppTimer: Show(Mode::kTimer); break;
        case kAppPhoto: Show(Mode::kFrame); break;
        case kAppSettings: if (cb_.open_settings) cb_.open_settings(); break;
        default: break;
    }
}

void HomeScreen::OnAppClick(lv_event_t* e) {
    auto* self = static_cast<HomeScreen*>(lv_event_get_user_data(e));
    auto* obj = static_cast<lv_obj_t*>(lv_event_get_current_target(e));
    self->OpenApp((int)(intptr_t)lv_obj_get_user_data(obj));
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

void HomeScreen::StartLocked() {
    if (frame_ == nullptr) return;
    enabled_ = true;
    Show(Mode::kLock);
}

void HomeScreen::ShowLock() {
    if (!enabled_) return;
    hold_home_ = true;
    hold_home_ms_ = lv_tick_get();
    Show(Mode::kLock);
}

void HomeScreen::OpenTimer() {
    if (enabled_) Show(Mode::kTimer);
}

uint32_t HomeScreen::StatusColor() const {
    if (!enabled_) return 0;
    switch (mode_) {
        case Mode::kAssistant: return 0;
        case Mode::kInfo:
        case Mode::kTimer: return CurrentSkin().app_text;
        default: return 0xFFFFFF;
    }
}

void HomeScreen::OnFrameClick(lv_event_t* e) {
    static_cast<HomeScreen*>(lv_event_get_user_data(e))->GoHome();
}

// ================================================================ countdown
void HomeScreen::TickTimer() {
    int left = timer_left_s_;
    if (timer_end_ms_ != 0) {
        int64_t ms = timer_end_ms_ - NowMs();
        left = ms <= 0 ? 0 : (int)((ms + 999) / 1000);
        if (left == 0) {
            timer_end_ms_ = 0;
            timer_left_s_ = 0;
            if (timer_start_label_) lv_label_set_text(timer_start_label_, "Bắt đầu");
            Application::GetInstance().PlaySound(Lang::Sounds::OGG_POPUP);
            if (mode_ != Mode::kAssistant) Show(Mode::kTimer);
            ESP_LOGI(TAG, "timer done");
            if (cb_.timer_done) cb_.timer_done();
        }
    }
    if (left != timer_shown_) {
        timer_shown_ = left;
        if (timer_label_) lv_label_set_text_fmt(timer_label_, "%02d:%02d", left / 60, left % 60);
        for (auto& t : tiles_) {
            if (t.app == kAppTimer) FillFace(t, t.faces[t.cur], 0);
        }
    }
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
    }
    self->TickTimer();
}

// ================================================================ server data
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
    widgets_version_++;
    return true;
}

void HomeScreen::SetWallpaper(uint8_t* rgb565, int width, int height) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (src_) heap_caps_free(src_);
    src_ = rgb565;
    src_w_ = width;
    src_h_ = height;
    wall_dirty_ = true;
}

void HomeScreen::ApplyWallpaper() {
    // Metro tiles: see-through over a wallpaper, solid on black
    if (!CurrentSkin().ios) {
        for (auto& t : tiles_) {
            if (t.app == kAppPhoto) continue;
            lv_obj_set_style_bg_opa(t.obj, fit_ != nullptr ? LV_OPA_60 : LV_OPA_COVER, 0);
        }
    }
    for (lv_obj_t* img : wall_imgs_) {
        if (fit_ != nullptr) {
            lv_image_set_src(img, &fit_dsc_);
            lv_obj_remove_flag(img, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_image_set_src(img, nullptr);
            lv_obj_add_flag(img, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

// Scale and crop the decoded picture to cover the screen (nearest pixel).
void HomeScreen::FitWallpaper() {
    uint8_t* out = nullptr;
    int w = LV_HOR_RES, h = LV_VER_RES;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        wall_dirty_ = false;
        if (src_ != nullptr) {
            out = (uint8_t*)heap_caps_malloc((size_t)w * h * 2, MALLOC_CAP_SPIRAM);
            if (out == nullptr) {
                ESP_LOGW(TAG, "wallpaper: out of memory");
                return;
            }
            // cover: the source step per screen pixel, 16.16 fixed point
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
                for (int x = 0; x < w; x++, fx += step) *d++ = row[fx >> 16];
            }
        }
    }
    // detach the old picture everywhere before freeing it
    for (lv_obj_t* img : wall_imgs_) lv_image_set_src(img, nullptr);
    if (fit_) {
        lv_image_cache_drop(&fit_dsc_);
        heap_caps_free(fit_);
        fit_ = nullptr;
    }
    if (out != nullptr) {
        fit_ = out;
        memset(&fit_dsc_, 0, sizeof(fit_dsc_));
        fit_dsc_.header.magic = LV_IMAGE_HEADER_MAGIC;
        fit_dsc_.header.cf = LV_COLOR_FORMAT_RGB565;
        fit_dsc_.header.w = w;
        fit_dsc_.header.h = h;
        fit_dsc_.header.stride = w * 2;
        fit_dsc_.data_size = (uint32_t)w * h * 2;
        fit_dsc_.data = fit_;
        ESP_LOGI(TAG, "wallpaper %dx%d -> %dx%d", src_w_, src_h_, w, h);
    }
    ApplyWallpaper();
    for (auto& t : tiles_) {
        if (t.app == kAppPhoto) FillFace(t, t.faces[t.cur], 0);
    }
}

// ================================================================ tick
void HomeScreen::Tick(bool enabled, bool idle, bool dark) {
    if (frame_ == nullptr) return;
    dark_ = dark;
    if (!enabled) {
        if (enabled_ || covering_) {
            enabled_ = false;
            Show(Mode::kAssistant);
            covering_ = false;
        }
        return;
    }
    bool has_info;
    bool wall_dirty;
    uint32_t wv;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        has_info = !widgets_.empty();
        wall_dirty = wall_dirty_;
        wv = widgets_version_;
    }
    // a new look, or the server's cards appeared / went away: rebuild, stay on the same screen
    if (SkinKey() != skin_key_ || has_info != built_with_info_) {
        skin_key_ = SkinKey();
        Mode m = mode_;
        int id = info_id_;
        bool was = enabled_;
        DestroyAll();
        apps_.ApplySkin();
        BuildAll();
        if (was) Show(m, id);
    }
    if (!enabled_) {
        enabled_ = true;
        Show(Mode::kLock);
    }
    if (wall_dirty) FitWallpaper();

    uint32_t key = apps_.version() * 131 + wv;
    if (key != data_key_) {
        data_key_ = key;
        Refresh(true);
    }
    if (hold_home_ && (idle || lv_tick_elaps(hold_home_ms_) > 6000)) hold_home_ = false;
    if (!idle && !hold_home_ && mode_ != Mode::kAssistant) Show(Mode::kAssistant);

    struct tm t;
    if (Now(&t) && t.tm_min != last_minute_) {
        last_minute_ = t.tm_min;
        Refresh(false);
    }
    if (mode_ == Mode::kHome && ++flip_ticks_ >= 9) {   // ~3.6 s
        flip_ticks_ = 0;
        FlipNext();
    }
    TickTimer();
    if (mode_ == Mode::kInfo) apps_.Tick();
}
