#pragma once

#include <lvgl.h>

#include <cstdint>

// Two looks for the same phone-like shell (lock screen, home screen, apps, quick panel):
// Windows Phone (Metro: flat live tiles, black, accent colour) and iPhone (rounded icons,
// widgets, dock, light apps). Chosen with the "Giao diện" tile / settings row, or per agent
// from the admin (profile "ui_style"). Only the active look is built.
enum class UiStyle : int { kMetro = 0, kIos = 1 };

struct Skin {
    UiStyle style;
    bool ios;
    uint32_t accent;
    // apps
    uint32_t app_bg, app_text, app_muted;
    uint32_t card_bg;          // list items (iOS) - Metro has no cards
    int32_t card_radius;
    bool cards;
    // pull-down panel
    uint32_t panel_bg;
    int32_t panel_radius;
    uint32_t tile_off, tile_off_fg, tile_on, tile_on_fg;
    int32_t tile_radius;
    // fonts
    const lv_font_t* big;      // light 96 px: digits : ° - / (clocks, temperatures)
    const lv_font_t* title;    // light 42 px: lowercase Vietnamese (Metro titles, lock date)
    const lv_font_t* small;    // 16 px, full Vietnamese
};

constexpr int kAccentCount = 8;
uint32_t AccentColor(int index);
UiStyle EffectiveStyle();       // admin profile first, then the local choice
const Skin& CurrentSkin();      // LVGL task only
uint32_t SkinKey();             // changes when the look or the accent changes
const char* StyleName(int style);   // 0 metro, 1 ios, 2 face
// The look picked in the settings / quick panel. set_home turns the phone shell on/off
// (off = robot face only). Returns false when the admin's profile decides the look.
bool ApplyStyleChoice(int choice, void (*set_home)(void* ctx, bool on), void* ctx);
bool StyleForcedByAdmin();
