#include "extras_ui.h"

#include "application.h"
#include "board.h"
#include "backlight.h"
#include "robot_profile.h"

#include <esp_log.h>

#include <esp_heap_caps.h>

#include <ctime>

// QR encoder: the Nayuki qrcodegen library is already linked in (bundled by the
// esp_emote_gfx component). LVGL's own copy (LV_USE_QRCODE) would clash with it,
// so declare the three functions we need and draw the modules on a canvas.
extern "C" {
bool qrcodegen_encodeText(const char* text, uint8_t tempBuffer[], uint8_t qrcode[], int ecl,
                          int minVersion, int maxVersion, int mask, bool boostEcl);
int qrcodegen_getSize(const uint8_t qrcode[]);
bool qrcodegen_getModule(const uint8_t qrcode[], int x, int y);
}

#define TAG "ExtrasUi"

namespace {
constexpr uint32_t kLightAccent = 0x0E7C86;
constexpr uint32_t kDarkAccent = 0x5EEAD4;
constexpr int kFaceY = -30;
constexpr int kFaceYWithBox = -90;

lv_obj_t* Plain(lv_obj_t* parent) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    return o;
}
}  // namespace

void ExtrasUi::Setup(const Hooks& hooks) {
    h_ = hooks;

    // Idle box: info card on top, quick buttons below, near the bottom of the screen.
    idle_box_ = Plain(h_.screen);
    lv_obj_set_size(idle_box_, LV_HOR_RES - 32, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(idle_box_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(idle_box_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(idle_box_, 12, 0);
    lv_obj_align(idle_box_, LV_ALIGN_BOTTOM_MID, 0, -40);
    lv_obj_add_flag(idle_box_, LV_OBJ_FLAG_HIDDEN);

    info_label_ = lv_label_create(idle_box_);
    lv_obj_set_width(info_label_, lv_pct(100));
    lv_label_set_long_mode(info_label_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(info_label_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_radius(info_label_, 18, 0);
    lv_obj_set_style_bg_opa(info_label_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(info_label_, 1, 0);
    lv_obj_set_style_pad_hor(info_label_, 16, 0);
    lv_obj_set_style_pad_ver(info_label_, 10, 0);

    buttons_row_ = Plain(idle_box_);
    lv_obj_set_size(buttons_row_, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(buttons_row_, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(buttons_row_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(buttons_row_, 10, 0);
    lv_obj_set_style_pad_column(buttons_row_, 10, 0);

    // QR card in the middle of the screen; tap to close.
    qr_card_ = lv_obj_create(h_.screen);
    lv_obj_set_size(qr_card_, 330, LV_SIZE_CONTENT);
    lv_obj_set_style_radius(qr_card_, 24, 0);
    lv_obj_set_style_bg_color(qr_card_, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(qr_card_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(qr_card_, 0, 0);
    lv_obj_set_style_shadow_width(qr_card_, 30, 0);
    lv_obj_set_style_shadow_opa(qr_card_, LV_OPA_30, 0);
    lv_obj_set_style_pad_all(qr_card_, 20, 0);
    lv_obj_set_style_pad_row(qr_card_, 12, 0);
    lv_obj_remove_flag(qr_card_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_flex_flow(qr_card_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(qr_card_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_align(qr_card_, LV_ALIGN_CENTER, 0, -40);
    lv_obj_add_flag(qr_card_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(qr_card_, OnQrClick, LV_EVENT_CLICKED, this);
    qr_buf_ = heap_caps_malloc(kQrPx * kQrPx * 2, MALLOC_CAP_SPIRAM);
    if (qr_buf_ != nullptr) {
        qr_ = lv_canvas_create(qr_card_);
        lv_canvas_set_buffer(qr_, qr_buf_, kQrPx, kQrPx, LV_COLOR_FORMAT_RGB565);
        lv_canvas_fill_bg(qr_, lv_color_white(), LV_OPA_COVER);
    }
    qr_caption_ = lv_label_create(qr_card_);
    lv_obj_set_width(qr_caption_, lv_pct(100));
    lv_label_set_long_mode(qr_caption_, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(qr_caption_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_color(qr_caption_, lv_color_hex(0x13304D), 0);
    lv_obj_add_flag(qr_card_, LV_OBJ_FLAG_HIDDEN);
}

void ExtrasUi::Rebuild(bool dark) {
    RobotProfile p = RobotProfileStore::Instance().Get();
    uint32_t accent = dark ? kDarkAccent : kLightAccent;

    lv_label_set_text(info_label_, p.idle_info.c_str());
    lv_obj_set_style_bg_color(info_label_, lv_color_hex(dark ? 0x111827 : 0xFFFFFF), 0);
    lv_obj_set_style_border_color(info_label_, lv_color_hex(dark ? 0x1F2A3C : 0xDCE4EC), 0);
    lv_obj_set_style_text_color(info_label_, lv_color_hex(dark ? 0xE8EEF6 : 0x13304D), 0);
    if (p.idle_info.empty()) lv_obj_add_flag(info_label_, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_remove_flag(info_label_, LV_OBJ_FLAG_HIDDEN);

    lv_obj_clean(buttons_row_);
    says_.clear();
    for (size_t i = 0; i < p.buttons.size(); i++) {
        says_.push_back(p.buttons[i].say);
        lv_obj_t* btn = lv_button_create(buttons_row_);
        lv_obj_set_height(btn, 58);
        lv_obj_set_style_radius(btn, 29, 0);
        lv_obj_set_style_pad_hor(btn, 22, 0);
        lv_obj_set_style_bg_color(btn, lv_color_hex(accent), 0);
        lv_obj_set_style_shadow_width(btn, 0, 0);
        lv_obj_add_event_cb(btn, OnButton, LV_EVENT_CLICKED, this);
        lv_obj_set_user_data(btn, (void*)(uintptr_t)i);
        lv_obj_t* label = lv_label_create(btn);
        lv_label_set_text(label, p.buttons[i].label.c_str());
        lv_obj_set_style_text_color(label, lv_color_hex(dark ? 0x05070C : 0xFFFFFF), 0);
        lv_obj_center(label);
    }
    if (p.buttons.empty()) lv_obj_add_flag(buttons_row_, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_remove_flag(buttons_row_, LV_OBJ_FLAG_HIDDEN);

    has_idle_content_ = !p.idle_info.empty() || !p.buttons.empty();
    if (h_.notice) {
        if (p.camera_notice) lv_obj_remove_flag(h_.notice, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(h_.notice, LV_OBJ_FLAG_HIDDEN);
    }
    built_dark_ = dark;
}

void ExtrasUi::SetIdleBoxVisible(bool on) {
    if (on == idle_box_on_) return;
    idle_box_on_ = on;
    if (on) {
        lv_obj_remove_flag(idle_box_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(idle_box_);
        if (h_.bottom_bar && !lv_obj_has_flag(h_.bottom_bar, LV_OBJ_FLAG_HIDDEN)) {
            lv_obj_add_flag(h_.bottom_bar, LV_OBJ_FLAG_HIDDEN);
            hid_bottom_bar_ = true;
        }
    } else {
        lv_obj_add_flag(idle_box_, LV_OBJ_FLAG_HIDDEN);
        if (hid_bottom_bar_ && h_.bottom_bar) lv_obj_remove_flag(h_.bottom_bar, LV_OBJ_FLAG_HIDDEN);
        hid_bottom_bar_ = false;
    }
    if (landscape_) return;   // the box has its own column on the right
    int y = on ? kFaceYWithBox : kFaceY;
    if (h_.face) lv_obj_align(h_.face, LV_ALIGN_CENTER, 0, y);
    if (h_.emoji_box) lv_obj_align(h_.emoji_box, LV_ALIGN_CENTER, 0, y);
}

void ExtrasUi::UpdateSleep(bool idle) {
    RobotProfile p = RobotProfileStore::Instance().Get();
    bool want = false;
    if (p.sleep_from >= 0 && idle) {
        time_t now = time(nullptr);
        struct tm tm_now;
        localtime_r(&now, &tm_now);
        if (tm_now.tm_year + 1900 >= 2025) {   // clock set from the server
            int m = tm_now.tm_hour * 60 + tm_now.tm_min;
            bool in = p.sleep_from < p.sleep_to ? (m >= p.sleep_from && m < p.sleep_to)
                                                : (m >= p.sleep_from || m < p.sleep_to);
            // a touch wakes the screen for a minute
            want = in && lv_display_get_inactive_time(nullptr) > 60000;
        }
    }
    if (want == sleeping_.load()) return;
    sleeping_ = want;
    auto* backlight = Board::GetInstance().GetBacklight();
    if (want) {
        ESP_LOGI(TAG, "sleep schedule: screen off");
        if (backlight) backlight->SetBrightness(0, false);
    } else {
        ESP_LOGI(TAG, "sleep schedule: screen on");
        if (backlight) backlight->RestoreBrightness();
    }
}

void ExtrasUi::Tick(bool idle, bool dark) {
    if (idle_box_ == nullptr) return;
    uint32_t v = RobotProfileStore::Instance().version();
    if (v != profile_version_ || dark != built_dark_) {
        profile_version_ = v;
        Rebuild(dark);
    }
    // (the clinic-hours schedule lives in RobotFaceDisplay::TickQuick: the phone shell is always on)

    // QR requests from the MCP tool
    {
        std::lock_guard<std::mutex> lock(qr_mutex_);
        if (qr_pending_) {
            qr_pending_ = false;
            DrawQr(qr_text_);
            lv_label_set_text(qr_caption_, qr_caption_text_.c_str());
            if (qr_caption_text_.empty()) lv_obj_add_flag(qr_caption_, LV_OBJ_FLAG_HIDDEN);
            else lv_obj_remove_flag(qr_caption_, LV_OBJ_FLAG_HIDDEN);
            qr_on_ = true;
            qr_hide_at_ = lv_tick_get() + (uint32_t)qr_seconds_ * 1000;
            lv_obj_remove_flag(qr_card_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(qr_card_);
        }
        if (qr_hide_pending_) {
            qr_hide_pending_ = false;
            qr_hide_at_ = lv_tick_get();
        }
    }
    if (qr_on_ && (int32_t)(lv_tick_get() - qr_hide_at_) >= 0) {
        qr_on_ = false;
        lv_obj_add_flag(qr_card_, LV_OBJ_FLAG_HIDDEN);
    }

    SetIdleBoxVisible(idle && has_idle_content_ && !sleeping_ && !qr_on_);
}

void ExtrasUi::DrawQr(const std::string& text) {
    if (qr_ == nullptr) return;
    constexpr int kBufLen = 3918;   // qrcodegen_BUFFER_LEN_MAX (version 40)
    uint8_t* qrcode = (uint8_t*)heap_caps_malloc(kBufLen, MALLOC_CAP_SPIRAM);
    uint8_t* temp = (uint8_t*)heap_caps_malloc(kBufLen, MALLOC_CAP_SPIRAM);
    lv_canvas_fill_bg(qr_, lv_color_white(), LV_OPA_COVER);
    // ECC medium (1), versions 1..20, automatic mask (-1)
    if (qrcode && temp && qrcodegen_encodeText(text.c_str(), temp, qrcode, 1, 1, 20, -1, true)) {
        int n = qrcodegen_getSize(qrcode);
        int border = 2;
        int scale = kQrPx / (n + 2 * border);
        if (scale < 1) scale = 1;
        int offset = (kQrPx - n * scale) / 2;
        lv_color_t dark = lv_color_hex(0x13304D);
        for (int y = 0; y < n; y++) {
            for (int x = 0; x < n; x++) {
                if (!qrcodegen_getModule(qrcode, x, y)) continue;
                for (int dy = 0; dy < scale; dy++)
                    for (int dx = 0; dx < scale; dx++)
                        lv_canvas_set_px(qr_, offset + x * scale + dx, offset + y * scale + dy, dark, LV_OPA_COVER);
            }
        }
    } else {
        ESP_LOGW(TAG, "QR: cannot encode %d bytes", (int)text.size());
    }
    if (qrcode) heap_caps_free(qrcode);
    if (temp) heap_caps_free(temp);
    lv_obj_invalidate(qr_);
}

void ExtrasUi::SetLandscape(bool on) {
    landscape_ = on;
    if (idle_box_ == nullptr) return;
    if (on) {
        lv_obj_set_width(idle_box_, 330);
        lv_obj_align(idle_box_, LV_ALIGN_RIGHT_MID, -20, 24);
        lv_obj_align(qr_card_, LV_ALIGN_CENTER, 0, 10);
    } else {
        lv_obj_set_width(idle_box_, LV_HOR_RES - 32);
        lv_obj_align(idle_box_, LV_ALIGN_BOTTOM_MID, 0, -40);
        lv_obj_align(qr_card_, LV_ALIGN_CENTER, 0, -40);
    }
    if (!on) {   // portrait: the face moves up while the idle box is shown
        int y = idle_box_on_ ? kFaceYWithBox : kFaceY;
        if (h_.face) lv_obj_align(h_.face, LV_ALIGN_CENTER, 0, y);
        if (h_.emoji_box) lv_obj_align(h_.emoji_box, LV_ALIGN_CENTER, 0, y);
    }
}

void ExtrasUi::ShowQr(const std::string& text, const std::string& caption, int seconds) {
    std::lock_guard<std::mutex> lock(qr_mutex_);
    qr_text_ = text;
    qr_caption_text_ = caption;
    qr_seconds_ = seconds < 5 ? 5 : (seconds > 600 ? 600 : seconds);
    qr_pending_ = true;
}

void ExtrasUi::HideQr() {
    std::lock_guard<std::mutex> lock(qr_mutex_);
    qr_hide_pending_ = true;
}

void ExtrasUi::OnButton(lv_event_t* e) {
    auto* self = static_cast<ExtrasUi*>(lv_event_get_user_data(e));
    auto* btn = static_cast<lv_obj_t*>(lv_event_get_target(e));
    size_t i = (size_t)(uintptr_t)lv_obj_get_user_data(btn);
    if (i >= self->says_.size()) return;
    std::string text = self->says_[i];
    ESP_LOGI(TAG, "quick button %d: %s", (int)i, text.c_str());
    auto& app = Application::GetInstance();
    app.Schedule([text]() { Application::GetInstance().WakeWordInvoke(text); });
}

void ExtrasUi::OnQrClick(lv_event_t* e) {
    static_cast<ExtrasUi*>(lv_event_get_user_data(e))->HideQr();
}
