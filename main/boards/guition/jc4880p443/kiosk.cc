#include "kiosk.h"

#include "robot_profile.h"
#include "settings.h"

#include <esp_log.h>
#include <lvgl.h>

#include <cctype>
#include <cstdio>

#define TAG "Kiosk"

namespace kiosk {
namespace {

constexpr uint32_t kUnlockMs = 2 * 60 * 1000;
constexpr int kMaxFails = 5;
constexpr uint32_t kBlockMs = 30 * 1000;
constexpr size_t kMinLen = 4, kMaxLen = 8;
constexpr uint32_t kBg = 0x0B0F17, kKey = 0x1C2433, kText = 0xE8EEF6, kMuted = 0x9AA8BA,
                   kAccent = 0x1BA1E2, kRed = 0xF87171;

enum class Mode { kVerify, kNew, kConfirm };

struct Pad {
    lv_obj_t* root = nullptr;
    lv_obj_t* title = nullptr;
    lv_obj_t* dots = nullptr;
    lv_obj_t* msg = nullptr;
    Mode mode = Mode::kVerify;
    std::string entry, first;
    std::function<void()> on_ok;
    std::function<void(bool)> on_setup;
};

Pad g_pad;
bool g_unlocked = false;
uint32_t g_unlocked_ms = 0;
int g_fails = 0;
uint32_t g_blocked_ms = 0;   // 0 = not blocked

bool ValidPin(const std::string& p) {
    if (p.size() < kMinLen || p.size() > kMaxLen) return false;
    for (char c : p) if (!isdigit((unsigned char)c)) return false;
    return true;
}

std::string LocalPin() {
    Settings s("robot", false);
    return s.GetString("kiosk_pin", "");
}

std::string Pin() {
    std::string admin = RobotProfileStore::Instance().Get().kiosk_pin;
    if (ValidPin(admin)) return admin;
    std::string local = LocalPin();
    return ValidPin(local) ? local : "";
}

void Close() {
    if (g_pad.root != nullptr) lv_obj_delete_async(g_pad.root);   // called from a key inside it
    g_pad.root = g_pad.title = g_pad.dots = g_pad.msg = nullptr;
    g_pad.entry.clear();
    g_pad.first.clear();
}

void SetMessage(const char* text, uint32_t color) {
    if (g_pad.msg == nullptr) return;
    lv_obj_set_style_text_color(g_pad.msg, lv_color_hex(color), 0);
    lv_label_set_text(g_pad.msg, text);
}

void RefreshDots() {
    if (g_pad.dots == nullptr) return;
    lv_obj_clean(g_pad.dots);
    size_t n = g_pad.entry.size();
    size_t shown = n < kMinLen ? kMinLen : n;
    for (size_t i = 0; i < shown; i++) {
        lv_obj_t* d = lv_obj_create(g_pad.dots);
        lv_obj_set_size(d, 18, 18);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_pad_all(d, 0, 0);
        lv_obj_set_style_border_width(d, 2, 0);
        lv_obj_set_style_border_color(d, lv_color_hex(kText), 0);
        lv_obj_set_style_bg_color(d, lv_color_hex(kText), 0);
        lv_obj_set_style_bg_opa(d, i < n ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_remove_flag(d, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_remove_flag(d, LV_OBJ_FLAG_CLICKABLE);
    }
}

void SetTitle() {
    if (g_pad.title == nullptr) return;
    lv_label_set_text(g_pad.title, g_pad.mode == Mode::kVerify ? "Nhập mã PIN"
                                   : g_pad.mode == Mode::kNew  ? "Đặt mã PIN mới (4-8 số)"
                                                               : "Nhập lại mã PIN");
}

void Submit() {
    std::string entry = g_pad.entry;
    g_pad.entry.clear();
    if (g_pad.mode == Mode::kVerify) {
        if (g_blocked_ms != 0 && lv_tick_elaps(g_blocked_ms) < kBlockMs) {
            char buf[64];
            snprintf(buf, sizeof(buf), "Thử lại sau %d giây",
                     (int)((kBlockMs - lv_tick_elaps(g_blocked_ms)) / 1000) + 1);
            SetMessage(buf, kRed);
            RefreshDots();
            return;
        }
        g_blocked_ms = 0;
        if (!entry.empty() && entry == Pin()) {
            ESP_LOGI(TAG, "unlocked");
            g_fails = 0;
            g_unlocked = true;
            g_unlocked_ms = lv_tick_get();
            auto then = std::move(g_pad.on_ok);
            Close();
            if (then) then();
            return;
        }
        ESP_LOGW(TAG, "wrong PIN");
        if (++g_fails >= kMaxFails) {
            g_fails = 0;
            g_blocked_ms = lv_tick_get() | 1;
            SetMessage("Sai quá nhiều lần, thử lại sau 30 giây", kRed);
        } else {
            SetMessage("Sai mã PIN", kRed);
        }
        RefreshDots();
        return;
    }
    if (!ValidPin(entry)) {
        SetMessage("Mã PIN cần 4-8 số", kRed);
        RefreshDots();
        return;
    }
    if (g_pad.mode == Mode::kNew) {
        g_pad.first = entry;
        g_pad.mode = Mode::kConfirm;
        SetTitle();
        SetMessage("", kMuted);
        RefreshDots();
        return;
    }
    if (entry != g_pad.first) {
        g_pad.first.clear();
        g_pad.mode = Mode::kNew;
        SetTitle();
        SetMessage("Hai lần nhập không khớp", kRed);
        RefreshDots();
        return;
    }
    {
        Settings s("robot", true);
        s.SetString("kiosk_pin", entry);
    }
    ESP_LOGI(TAG, "local PIN set");
    g_unlocked = true;   // the staff member who set it stays in
    g_unlocked_ms = lv_tick_get();
    auto done = std::move(g_pad.on_setup);
    Close();
    if (done) done(true);
}

void OnKey(lv_event_t* e) {
    int key = (int)(intptr_t)lv_event_get_user_data(e);
    if (key >= 0 && key <= 9) {
        if (g_pad.entry.size() < kMaxLen) g_pad.entry.push_back((char)('0' + key));
        if (g_pad.mode == Mode::kVerify || g_pad.entry.size() == 1) SetMessage("", kMuted);
        RefreshDots();
    } else if (key == 10) {   // Xoá
        if (!g_pad.entry.empty()) g_pad.entry.pop_back();
        RefreshDots();
    } else if (key == 11) {   // OK
        Submit();
    } else {                  // Huỷ
        auto done = std::move(g_pad.on_setup);
        Close();
        if (done) done(false);
    }
}

lv_obj_t* Key(lv_obj_t* parent, const char* text, int id, uint32_t bg, uint32_t fg) {
    lv_obj_t* b = lv_button_create(parent);
    lv_obj_set_size(b, 112, 78);
    lv_obj_set_style_radius(b, 16, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(bg), 0);
    lv_obj_add_event_cb(b, OnKey, LV_EVENT_CLICKED, (void*)(intptr_t)id);
    lv_obj_t* l = lv_label_create(b);
    lv_obj_set_style_text_color(l, lv_color_hex(fg), 0);
    lv_label_set_text(l, text);
    lv_obj_center(l);
    return b;
}

void Open(Mode mode) {
    if (g_pad.root != nullptr) Close();
    g_pad.mode = mode;
    g_pad.entry.clear();
    g_pad.first.clear();

    lv_obj_t* root = lv_obj_create(lv_layer_top());
    g_pad.root = root;
    lv_obj_set_size(root, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_pos(root, 0, 0);
    lv_obj_set_style_bg_color(root, lv_color_hex(kBg), 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(root, 0, 0);
    lv_obj_set_style_radius(root, 0, 0);
    lv_obj_set_style_pad_all(root, 0, 0);
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);   // swallow touches meant for what is behind
    lv_obj_set_style_text_font(root, lv_obj_get_style_text_font(lv_screen_active(), LV_PART_MAIN), 0);
    lv_obj_set_style_text_color(root, lv_color_hex(kText), 0);
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(root, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(root, 16, 0);

    g_pad.title = lv_label_create(root);
    SetTitle();

    g_pad.dots = lv_obj_create(root);
    lv_obj_set_size(g_pad.dots, LV_SIZE_CONTENT, 30);
    lv_obj_set_style_bg_opa(g_pad.dots, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(g_pad.dots, 0, 0);
    lv_obj_set_style_pad_all(g_pad.dots, 0, 0);
    lv_obj_set_style_pad_column(g_pad.dots, 16, 0);
    lv_obj_set_flex_flow(g_pad.dots, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(g_pad.dots, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(g_pad.dots, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(g_pad.dots, LV_OBJ_FLAG_CLICKABLE);
    RefreshDots();

    g_pad.msg = lv_label_create(root);
    lv_obj_set_width(g_pad.msg, LV_HOR_RES - 40);
    lv_obj_set_style_text_align(g_pad.msg, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(g_pad.msg, LV_LABEL_LONG_WRAP);
    lv_label_set_text(g_pad.msg, "");

    lv_obj_t* grid = lv_obj_create(root);
    lv_obj_set_size(grid, 3 * 112 + 2 * 14, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grid, 0, 0);
    lv_obj_set_style_pad_all(grid, 0, 0);
    lv_obj_set_style_pad_row(grid, 14, 0);
    lv_obj_set_style_pad_column(grid, 14, 0);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_remove_flag(grid, LV_OBJ_FLAG_SCROLLABLE);
    static const char* kDigits[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};
    for (int d = 1; d <= 9; d++) Key(grid, kDigits[d], d, kKey, kText);
    Key(grid, "Xoá", 10, kBg, kMuted);
    Key(grid, "0", 0, kKey, kText);
    Key(grid, "OK", 11, kAccent, 0xFFFFFF);

    lv_obj_t* cancel = Key(root, "Huỷ", 12, kBg, kMuted);
    lv_obj_set_width(cancel, 3 * 112 + 2 * 14);
    lv_obj_move_foreground(root);
}

}  // namespace

bool Enabled() { return !Pin().empty(); }

bool ForcedByAdmin() { return ValidPin(RobotProfileStore::Instance().Get().kiosk_pin); }

bool Locked() {
    if (g_unlocked && lv_tick_elaps(g_unlocked_ms) > kUnlockMs) g_unlocked = false;
    return !g_unlocked && Enabled();
}

void Relock() { g_unlocked = false; }

bool PadOpen() { return g_pad.root != nullptr; }

void Guard(std::function<void()> then) {
    if (!Locked()) {
        if (then) then();
        return;
    }
    g_pad.on_setup = nullptr;
    Open(Mode::kVerify);
    g_pad.on_ok = std::move(then);
}

void SetupPin(std::function<void(bool)> done) {
    g_pad.on_ok = nullptr;
    Open(Mode::kNew);
    g_pad.on_setup = std::move(done);
}

void ClearLocalPin() {
    Settings s("robot", true);
    s.EraseKey("kiosk_pin");
    ESP_LOGI(TAG, "local PIN cleared");
}

}  // namespace kiosk
