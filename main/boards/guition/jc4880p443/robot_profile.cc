#include "robot_profile.h"

#include "settings.h"

#include <cJSON.h>
#include <esp_log.h>

#include <cstdio>

#define TAG "RobotProfile"

RobotProfileStore& RobotProfileStore::Instance() {
    static RobotProfileStore store;
    return store;
}

static int ParseClock(const cJSON* item) {
    if (!cJSON_IsString(item)) return -1;
    int h = 0, m = 0;
    if (sscanf(item->valuestring, "%d:%d", &h, &m) != 2 || h < 0 || h > 23 || m < 0 || m > 59) return -1;
    return h * 60 + m;
}

bool RobotProfileStore::Parse(const std::string& json, RobotProfile& out, std::string* error) {
    cJSON* root = cJSON_Parse(json.c_str());
    if (root == nullptr || !cJSON_IsObject(root)) {
        if (root) cJSON_Delete(root);
        if (error) *error = "profile is not a JSON object";
        return false;
    }
    RobotProfile p;
    auto flag = [&](const char* key, bool& dst) {
        cJSON* v = cJSON_GetObjectItem(root, key);
        if (cJSON_IsBool(v)) dst = cJSON_IsTrue(v);
    };
    flag("greet", p.greet);
    flag("camera_notice", p.camera_notice);
    flag("lip_sync", p.lip_sync);
    cJSON* info = cJSON_GetObjectItem(root, "idle_info");
    if (cJSON_IsString(info)) p.idle_info = std::string(info->valuestring).substr(0, 300);
    cJSON* buttons = cJSON_GetObjectItem(root, "buttons");
    if (cJSON_IsArray(buttons)) {
        cJSON* b = nullptr;
        cJSON_ArrayForEach(b, buttons) {
            if (p.buttons.size() >= 4) break;
            cJSON* label = cJSON_GetObjectItem(b, "label");
            cJSON* say = cJSON_GetObjectItem(b, "say");
            if (!cJSON_IsString(label) || label->valuestring[0] == '\0') continue;
            QuickButton qb;
            qb.label = std::string(label->valuestring).substr(0, 40);
            qb.say = cJSON_IsString(say) && say->valuestring[0] ? std::string(say->valuestring).substr(0, 200) : qb.label;
            p.buttons.push_back(qb);
        }
    }
    cJSON* sleep = cJSON_GetObjectItem(root, "sleep");
    if (cJSON_IsObject(sleep)) {
        p.sleep_from = ParseClock(cJSON_GetObjectItem(sleep, "from"));
        p.sleep_to = ParseClock(cJSON_GetObjectItem(sleep, "to"));
        if (p.sleep_from < 0 || p.sleep_to < 0 || p.sleep_from == p.sleep_to) {
            p.sleep_from = p.sleep_to = -1;
        }
    }
    cJSON* home = cJSON_GetObjectItem(root, "home");
    if (cJSON_IsBool(home)) p.home = cJSON_IsTrue(home) ? 1 : 0;
    cJSON* style = cJSON_GetObjectItem(root, "ui_style");
    if (cJSON_IsString(style)) {
        std::string v = style->valuestring;
        p.ui_style = v == "metro" ? 0 : v == "ios" ? 1 : -1;   // old "face" = no override
    }
    cJSON* pin = cJSON_GetObjectItem(root, "kiosk_pin");
    if (cJSON_IsString(pin)) p.kiosk_pin = std::string(pin->valuestring).substr(0, 8);
    cJSON* orient = cJSON_GetObjectItem(root, "orientation");
    if (cJSON_IsString(orient)) {
        std::string o = orient->valuestring;
        p.orientation = o == "portrait" ? 0 : o == "landscape" ? 1 : o == "landscape_flip" ? 2 : -1;
    }
    cJSON_Delete(root);
    out = p;
    return true;
}

void RobotProfileStore::Load() {
    Settings robot("robot", false);
    std::string json = robot.GetString("profile", "");
    if (json.empty()) return;
    RobotProfile p;
    std::string err;
    if (Parse(json, p, &err)) {
        std::lock_guard<std::mutex> lock(mutex_);
        profile_ = p;
        greet_ = p.greet;
        lip_sync_ = p.lip_sync;
        orientation_ = p.orientation;
        home_ = p.home;
        ui_style_ = p.ui_style;
        version_++;
        ESP_LOGI(TAG, "loaded: greet=%d buttons=%d sleep=%d-%d", p.greet, (int)p.buttons.size(), p.sleep_from, p.sleep_to);
    } else {
        ESP_LOGW(TAG, "stored profile ignored: %s", err.c_str());
    }
}

bool RobotProfileStore::SetFromJson(const std::string& json, std::string* error) {
    RobotProfile p;
    if (!Parse(json, p, error)) return false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        profile_ = p;
        greet_ = p.greet;
        lip_sync_ = p.lip_sync;
        orientation_ = p.orientation;
        home_ = p.home;
        ui_style_ = p.ui_style;
        version_++;
    }
    Settings robot("robot", true);
    robot.SetString("profile", json);
    ESP_LOGI(TAG, "set: greet=%d notice=%d lip=%d buttons=%d sleep=%d-%d", p.greet, p.camera_notice,
             p.lip_sync, (int)p.buttons.size(), p.sleep_from, p.sleep_to);
    return true;
}

RobotProfile RobotProfileStore::Get() {
    std::lock_guard<std::mutex> lock(mutex_);
    return profile_;
}
