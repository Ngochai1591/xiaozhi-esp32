#pragma once

#include <functional>
#include <string>
#include <vector>

// Weather for the "Thời tiết" app, fetched by the robot itself from Open-Meteo
// (free, no API key) every 30 minutes. The location is set from the admin with
// self.home.set_location and kept in NVS; the default is Ho Chi Minh City.
struct WeatherData {
    bool ok = false;
    std::string place;
    float temp = 0;
    int humidity = 0;
    int code = 0;            // WMO weather code
    float hi = 0, lo = 0;    // today
    struct Hour { int hour; int code; float temp; };
    struct Day { int wday; int code; float hi, lo; };   // wday 0 = Sunday
    std::vector<Hour> hours; // next hours
    std::vector<Day> days;   // the next days (not today)
    long fetched_at = 0;     // time(nullptr)
};

// Vietnamese description of a WMO weather code ("Nắng", "Mưa nhẹ", ...)
const char* WeatherText(int code);

class WeatherService {
public:
    static WeatherService& Instance();
    void Start(std::function<void(const WeatherData&)> on_update);
    void SetLocation(const std::string& name, double lat, double lon);
    void RefreshNow();   // fetch again now (pull to refresh). Any task.

private:
    static void TaskEntry(void* arg);
    void Loop();
    bool Fetch(WeatherData& out);
    std::function<void(const WeatherData&)> on_update_;
    void* task_ = nullptr;
};
