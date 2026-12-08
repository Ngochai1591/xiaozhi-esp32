#include "ui_skin.h"

#include "quick_state.h"
#include "robot_profile.h"

LV_FONT_DECLARE(font_bvpl_96_4);
LV_FONT_DECLARE(font_bvpl_42_4);
LV_FONT_DECLARE(font_bvp_16_4);

namespace {
// Windows Phone accent colours
const uint32_t kAccents[kAccentCount] = {0x00ABA9, 0x1BA1E2, 0xE51400, 0x60A917,
                                         0xF09609, 0xD80073, 0x6A00FF, 0x647687};
}  // namespace

uint32_t AccentColor(int index) {
    if (index < 0 || index >= kAccentCount) index = 0;
    return kAccents[index];
}

UiStyle EffectiveStyle() {
    int p = RobotProfileStore::Instance().ui_style();
    if (p == 0 || p == 1) return static_cast<UiStyle>(p);
    return QuickState::Get().ui_style.load() == 1 ? UiStyle::kIos : UiStyle::kMetro;
}

uint32_t SkinKey() {
    return (uint32_t)EffectiveStyle() * 100 + (uint32_t)QuickState::Get().accent.load();
}

const char* StyleName(int style) {
    switch (style) {
        case 0: return "Windows Phone";
        case 1: return "iPhone";
        default: return "Mặt robot";
    }
}

bool StyleForcedByAdmin() {
    int p = RobotProfileStore::Instance().ui_style();
    return p >= 0 && p <= 2;
}

bool ApplyStyleChoice(int choice, void (*set_home)(void* ctx, bool on), void* ctx) {
    if (StyleForcedByAdmin()) return false;
    auto& q = QuickState::Get();
    if (choice == 0 || choice == 1) {
        q.ui_style = choice;
        q.Save();
    }
    if (set_home) set_home(ctx, choice != 2);
    return true;
}

const Skin& CurrentSkin() {
    static Skin skin;
    static uint32_t key = 0xFFFFFFFF;
    uint32_t k = SkinKey();
    if (k == key) return skin;
    key = k;
    uint32_t accent = AccentColor(QuickState::Get().accent.load());
    bool ios = EffectiveStyle() == UiStyle::kIos;
    skin.style = ios ? UiStyle::kIos : UiStyle::kMetro;
    skin.ios = ios;
    skin.accent = accent;
    skin.big = &font_bvpl_96_4;
    skin.title = &font_bvpl_42_4;
    skin.small = &font_bvp_16_4;
    if (ios) {
        skin.app_bg = 0xF2F2F7;
        skin.app_text = 0x1C1C1E;
        skin.app_muted = 0x8E8E93;
        skin.card_bg = 0xFFFFFF;
        skin.card_radius = 16;
        skin.cards = true;
        skin.panel_bg = 0x1C1C1E;
        skin.panel_radius = 30;
        skin.tile_off = 0x3A3A3C;
        skin.tile_off_fg = 0xFFFFFF;
        skin.tile_on = 0xFFFFFF;
        skin.tile_on_fg = accent;
        skin.tile_radius = 22;
    } else {
        skin.app_bg = 0x000000;
        skin.app_text = 0xFFFFFF;
        skin.app_muted = 0x9A9A9A;
        skin.card_bg = 0x000000;
        skin.card_radius = 0;
        skin.cards = false;
        skin.panel_bg = 0x1F1F1F;
        skin.panel_radius = 0;
        skin.tile_off = 0x333333;
        skin.tile_off_fg = 0xFFFFFF;
        skin.tile_on = accent;
        skin.tile_on_fg = 0xFFFFFF;
        skin.tile_radius = 0;
    }
    return skin;
}
