#pragma once

#include <lvgl.h>

#include <atomic>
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
// Lists are kept in NVS. UI calls run on the LVGL task; the setters and getters are thread-safe.
class InfoApps {
public:
    enum Id { kWeather, kCalendar, kNotes, kNews, kCount };
    struct Item { std::string a, b, c; };   // event: time/title/date, note: text/meta, news: title/source/time

    void Setup(lv_obj_t* screen, const lv_font_t* icon_font);
    void ApplySkin();    // rebuild for a new look
    void Layout();
    void Show(int id);   // -1 hides them all
    void Tick();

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

    lv_obj_t* screen_ = nullptr;
    const lv_font_t* icon_font_ = nullptr;
    lv_obj_t* root_[kCount] = {};
    lv_obj_t* header_[kCount] = {};   // Metro: small upper-case app name
    lv_obj_t* title_[kCount] = {};
    lv_obj_t* body_[kCount] = {};
    int shown_ = -1;
    int built_day_ = -1;

    std::mutex mutex_;
    std::vector<Item> events_, notes_, news_;
    WeatherData weather_;
    bool dirty_[kCount] = {true, true, true, true};
    std::atomic<uint32_t> version_{1};
};
