#include "weather.h"

#include "board.h"
#include "settings.h"

#include <cJSON.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <wifi_manager.h>

#include <cstdio>
#include <cstring>
#include <ctime>
#include <mutex>

#define TAG "Weather"

namespace {
std::mutex g_mutex;
std::string g_place = "TP.HCM";
double g_lat = 10.8231, g_lon = 106.6297;

// "2026-12-07T18:00" -> 18 ; "2026-12-07" -> weekday
int HourOf(const char* iso) {
    const char* t = iso ? strchr(iso, 'T') : nullptr;
    return t ? atoi(t + 1) : -1;
}
int WeekdayOf(const char* date) {
    int y, m, d;
    if (date == nullptr || sscanf(date, "%d-%d-%d", &y, &m, &d) != 3) return 0;
    struct tm t = {};
    t.tm_year = y - 1900;
    t.tm_mon = m - 1;
    t.tm_mday = d;
    t.tm_hour = 12;
    mktime(&t);
    return t.tm_wday;
}
double Num(cJSON* arr, int i) {
    cJSON* v = cJSON_GetArrayItem(arr, i);
    return cJSON_IsNumber(v) ? v->valuedouble : 0;
}
}  // namespace

const char* WeatherText(int code) {
    if (code == 0) return "Trời quang";
    if (code <= 2) return "Ít mây";
    if (code == 3) return "Nhiều mây";
    if (code == 45 || code == 48) return "Sương mù";
    if (code >= 51 && code <= 57) return "Mưa phùn";
    if (code == 61 || code == 80) return "Mưa nhẹ";
    if (code == 63 || code == 81) return "Mưa";
    if (code == 65 || code == 82 || code == 66 || code == 67) return "Mưa to";
    if (code >= 71 && code <= 86) return "Tuyết";
    if (code >= 95) return "Dông";
    return "-";
}

WeatherService& WeatherService::Instance() {
    static WeatherService service;
    return service;
}

void WeatherService::Start(std::function<void(const WeatherData&)> on_update) {
    on_update_ = std::move(on_update);
    {
        Settings robot("robot", false);
        std::lock_guard<std::mutex> lock(g_mutex);
        std::string place = robot.GetString("wx_place", "");
        std::string lat = robot.GetString("wx_lat", "");
        std::string lon = robot.GetString("wx_lon", "");
        if (!place.empty() && !lat.empty() && !lon.empty()) {
            g_place = place;
            g_lat = atof(lat.c_str());
            g_lon = atof(lon.c_str());
        }
    }
    TaskHandle_t handle = nullptr;
    // Stack in PSRAM: internal RAM is short and the Wi-Fi co-processor driver needs it
    // (this task only does HTTP and JSON, no flash writes).
    if (xTaskCreateWithCaps(TaskEntry, "weather", 10 * 1024, this, 2, &handle, MALLOC_CAP_SPIRAM) != pdPASS) {
        ESP_LOGE(TAG, "cannot start the weather task");
    }
    task_ = handle;
}

void WeatherService::RefreshNow() {
    if (task_ != nullptr) xTaskNotifyGive(static_cast<TaskHandle_t>(task_));
}

void WeatherService::SetLocation(const std::string& name, double lat, double lon) {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_place = name;
        g_lat = lat;
        g_lon = lon;
    }
    Settings robot("robot", true);
    robot.SetString("wx_place", name);
    char buf[352];
    snprintf(buf, sizeof(buf), "%.4f", lat);
    robot.SetString("wx_lat", buf);
    snprintf(buf, sizeof(buf), "%.4f", lon);
    robot.SetString("wx_lon", buf);
    if (task_ != nullptr) xTaskNotifyGive((TaskHandle_t)task_);
}

void WeatherService::TaskEntry(void* arg) {
    static_cast<WeatherService*>(arg)->Loop();
}

void WeatherService::Loop() {
    while (true) {
        if (!WifiManager::GetInstance().IsConnected()) {
            vTaskDelay(pdMS_TO_TICKS(3000));
            continue;
        }
        WeatherData data;
        bool ok = Fetch(data);
        if (ok && on_update_) on_update_(data);
        // every 30 minutes, 2 minutes after a failure, at once after a new location
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(ok ? 30 * 60 * 1000 : 2 * 60 * 1000));
    }
}

bool WeatherService::Fetch(WeatherData& out) {
    double lat, lon;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        out.place = g_place;
        lat = g_lat;
        lon = g_lon;
    }
    char url[1024];
    snprintf(url, sizeof(url),
             "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&current=temperature_2m,relative_humidity_2m,weather_code"
             "&hourly=temperature_2m,weather_code&forecast_hours=6"
             "&daily=weather_code,temperature_2m_max,temperature_2m_min&forecast_days=4"
             "&timezone=auto",
             lat, lon);
    auto http = Board::GetInstance().GetNetwork()->CreateHttp(3);
    if (!http->Open("GET", url)) {
        ESP_LOGW(TAG, "cannot open %s", url);
        return false;
    }
    auto status = http->GetStatusCode();
    if (!status || *status != 200) {
        ESP_LOGW(TAG, "HTTP status %d", status ? *status : -1);
        http->Close();
        return false;
    }
    std::string body = http->ReadAll();
    http->Close();

    cJSON* root = cJSON_Parse(body.c_str());
    if (root == nullptr) {
        ESP_LOGW(TAG, "bad JSON (%u bytes)", (unsigned)body.size());
        return false;
    }
    cJSON* cur = cJSON_GetObjectItem(root, "current");
    cJSON* hourly = cJSON_GetObjectItem(root, "hourly");
    cJSON* daily = cJSON_GetObjectItem(root, "daily");
    if (!cJSON_IsObject(cur) || !cJSON_IsObject(daily)) {
        cJSON_Delete(root);
        ESP_LOGW(TAG, "unexpected answer");
        return false;
    }
    auto num = [](cJSON* obj, const char* key) {
        cJSON* v = cJSON_GetObjectItem(obj, key);
        return cJSON_IsNumber(v) ? v->valuedouble : 0.0;
    };
    out.temp = num(cur, "temperature_2m");
    out.humidity = (int)num(cur, "relative_humidity_2m");
    out.code = (int)num(cur, "weather_code");
    if (cJSON_IsObject(hourly)) {
        cJSON* t = cJSON_GetObjectItem(hourly, "time");
        cJSON* temp = cJSON_GetObjectItem(hourly, "temperature_2m");
        cJSON* code = cJSON_GetObjectItem(hourly, "weather_code");
        int n = cJSON_GetArraySize(t);
        for (int i = 0; i < n && i < 6; i++) {
            cJSON* ti = cJSON_GetArrayItem(t, i);
            out.hours.push_back({HourOf(cJSON_IsString(ti) ? ti->valuestring : nullptr),
                                 (int)Num(code, i), (float)Num(temp, i)});
        }
    }
    {
        cJSON* t = cJSON_GetObjectItem(daily, "time");
        cJSON* code = cJSON_GetObjectItem(daily, "weather_code");
        cJSON* hi = cJSON_GetObjectItem(daily, "temperature_2m_max");
        cJSON* lo = cJSON_GetObjectItem(daily, "temperature_2m_min");
        int n = cJSON_GetArraySize(t);
        for (int i = 0; i < n && i < 4; i++) {
            if (i == 0) {
                out.hi = Num(hi, 0);
                out.lo = Num(lo, 0);
                continue;
            }
            cJSON* ti = cJSON_GetArrayItem(t, i);
            out.days.push_back({WeekdayOf(cJSON_IsString(ti) ? ti->valuestring : nullptr),
                                (int)Num(code, i), (float)Num(hi, i), (float)Num(lo, i)});
        }
    }
    cJSON_Delete(root);
    out.ok = true;
    out.fetched_at = (long)time(nullptr);
    ESP_LOGI(TAG, "%s: %.1f C, code %d", out.place.c_str(), out.temp, out.code);
    return true;
}
