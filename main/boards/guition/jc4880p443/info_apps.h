#pragma once

#include <lvgl.h>

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "weather.h"

// Stand-alone apps of the home screen (they do not use the assistant), drawn in the
// current look (ui_skin.h):
//   Thời tiết  - fetched by the robot (weather.h)
//   Lịch       - month view drawn on the robot + today's events from the server
//   Ghi chú    - notes from the server (admin)
//   Tin tức    - headlines from the server (it reads the RSS feeds)
// Server side (MCP, user-only):
//   self.home.set_location {"name": "TP.HCM", "lat": "10.82", "lon": "106.63"}
//   self.home.set_events   {"events": "[{\"time\":\"08:00\",\"title\":\"...\",\"date\":\"2026-12-07\"}]"}
//   self.home.set_notes    {"notes":  "[{\"text\":\"...\",\"meta\":\"Hôm nay\"}]"}
//   self.home.set_news     {"news":   "[{\"title\":\"...\",\"source\":\"VnExpress\",\"time\":\"1 giờ trước\"}]"}
// Pull down in an app to refresh it: the weather is fetched again on the robot; for the
// others the server gets an MCP notification and answers with the setters above:
//   {"jsonrpc":"2.0","method":"notifications/refresh","params":{"app":"calendar"|"notes"|"news"}}
// Lists are kept in NVS. UI calls run on the LVGL task; the setters and getters are thread-safe.
class InfoApps {
public:
    enum Id { kWeather, kCalendar, kNotes, kNews, kCount };
    struct Item { std::string a, b, c; };   // event: time/title/date, note: text/meta, news: title/source/time

    void Setup(lv_obj_t* screen, const lv_font_t* icon_font);
    void ApplySkin();    // rebuild for a new look
    void Layout();
    void Show(int id);   // -1 hides them all
    lv_obj_t* Root(int id) const { return id >= 0 && id < kCount ? root_[id] : nullptr; }
    void Tick();
    // Pull to refresh: what to do for app `id` (InfoApps::Id). Called on the LVGL task.
    void SetRefreshHandler(std::function<void(int id)> handler) { refresh_ = std::move(handler); }
    // Touches from the display's input hook (LVGL task); covered = a panel is on top.
    void OnTouch(lv_event_code_t code, lv_point_t p, bool covered);

    bool SetEvents(const std::string& json, std::string* error);
    bool SetNotes(const std::string& json, std::string* error);
    bool SetNews(const std::string& json, std::string* error);
    void SetWeather(const WeatherData& data);

    // for live tiles, widgets and the lock screen
    uint32_t version() const { return version_.load(); }
    WeatherData Weather();
    std::vector<Item> TodayEvents();
    std::vector<Item> News();
    int NotesCount();
    bool WeatherSummary(std::string* title, std::string* text);

private:
    bool Parse(const std::string& json, const char* ka, const char* kb, const char* kc,
               std::vector<Item>* out, std::string* error);
    void Load();
    void BuildRoots();
    void Rebuild(int id);
    void BuildWeather(lv_obj_t* body);
    void BuildCalendar(lv_obj_t* body);
    void BuildList(lv_obj_t* body, const std::vector<Item>& items, bool news, const char* empty);
    void ShowPill(const char* text);
    void HidePill();

    lv_obj_t* screen_ = nullptr;
    const lv_font_t* icon_font_ = nullptr;
    lv_obj_t* root_[kCount] = {};
    lv_obj_t* header_[kCount] = {};   // Metro: small upper-case app name
    lv_obj_t* title_[kCount] = {};
    lv_obj_t* body_[kCount] = {};
    int shown_ = -1;
    int built_day_ = -1;

    // pull to refresh
    std::function<void(int)> refresh_;
    bool pull_on_ = false;
    int32_t pull_y0_ = 0, pull_dy_ = 0;
    lv_obj_t* pill_ = nullptr;
    lv_obj_t* pill_label_ = nullptr;
    int refreshing_ = -1;          // app waiting for new data
    uint32_t refresh_ms_ = 0, refresh_ver_ = 0, done_ms_ = 0;

    std::mutex mutex_;
    std::vector<Item> events_, notes_, news_;
    WeatherData weather_;
    bool dirty_[kCount] = {true, true, true, true};
    std::atomic<uint32_t> version_{1};
};
