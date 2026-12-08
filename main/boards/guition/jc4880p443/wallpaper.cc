#include "wallpaper.h"

#include "board.h"
#include "robot_face_display.h"
#include "settings.h"
#include "display/lvgl_display/jpg/jpeg_to_image.h"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <wifi_manager.h>

#include <cstring>
#include <memory>

#define TAG "Wallpaper"

static constexpr size_t kMaxJpegBytes = 3 * 1024 * 1024;

bool LoadWallpaper(const std::string& url, RobotFaceDisplay* display, std::string* error) {
    auto fail = [&](const std::string& msg) {
        ESP_LOGW(TAG, "%s", msg.c_str());
        if (error) *error = msg;
        return false;
    };
    if (display == nullptr) return fail("no display");
    auto http = Board::GetInstance().GetNetwork()->CreateHttp(3);
    if (!http->Open("GET", url)) return fail("cannot open " + url);
    auto status = http->GetStatusCode();
    if (!status || *status != 200) {
        http->Close();
        return fail("HTTP status " + (status ? std::to_string(*status) : std::string("?")));
    }
    size_t length = http->GetBodyLength();
    if (length == 0 || length > kMaxJpegBytes) {
        http->Close();
        return fail("image must be a JPEG of 1 byte .. 3 MB");
    }
    std::unique_ptr<uint8_t, decltype(&heap_caps_free)> data(
        (uint8_t*)heap_caps_malloc(length, MALLOC_CAP_SPIRAM), heap_caps_free);
    if (!data) {
        http->Close();
        return fail("out of memory");
    }
    size_t got = 0;
    while (got < length) {
        auto n = http->Read((char*)data.get() + got, length - got);
        if (!n) {
            http->Close();
            return fail("download failed");
        }
        if (*n == 0) break;
        got += *n;
    }
    http->Close();

    // The ESP JPEG decoder reads baseline JPEG only: say what the file is when it is not.
    {
        const uint8_t* d = data.get();
        if (got < 4 || d[0] != 0xFF || d[1] != 0xD8) {
            const char* kind = (got >= 4 && d[0] == 0x89 && d[1] == 'P') ? "PNG"
                             : (got >= 12 && memcmp(d + 8, "WEBP", 4) == 0) ? "WebP"
                             : (got >= 12 && memcmp(d + 4, "ftyp", 4) == 0) ? "HEIC/AVIF"
                             : (got >= 1 && d[0] == '<') ? "HTML (an error page?)" : "unknown";
            return fail(std::string("not a JPEG (") + kind + "): the server must send baseline JPEG");
        }
        for (size_t i = 2; i + 3 < got; ) {   // walk the markers up to the frame header
            if (d[i] != 0xFF) break;
            uint8_t m = d[i + 1];
            if (m == 0xC2 || m == 0xC6 || m == 0xCA || m == 0xCE) {
                return fail("progressive JPEG is not supported: re-encode as baseline JPEG");
            }
            if (m == 0xC0 || m == 0xC1 || m == 0xDA) break;   // baseline frame / scan: fine
            i += 2 + ((d[i + 2] << 8) | d[i + 3]);
        }
    }
    uint8_t* out = nullptr;
    size_t out_len = 0, w = 0, h = 0, stride = 0;
    // keep it near the screen size: the home screen crops it to 480x800 or 800x480
    if (jpeg_to_image_fit(data.get(), got, 1280, 1280, &out, &out_len, &w, &h, &stride) != ESP_OK ||
        out == nullptr) {
        return fail("not a JPEG the decoder accepts");
    }
    if (stride != w * 2) {   // repack to a tight RGB565 buffer
        uint8_t* tight = (uint8_t*)heap_caps_malloc(w * h * 2, MALLOC_CAP_SPIRAM);
        if (tight == nullptr) {
            heap_caps_free(out);
            return fail("out of memory");
        }
        for (size_t y = 0; y < h; y++) memcpy(tight + y * w * 2, out + y * stride, w * 2);
        heap_caps_free(out);
        out = tight;
    }
    display->SetWallpaper(out, (int)w, (int)h);
    ESP_LOGI(TAG, "loaded %u bytes -> %ux%u", (unsigned)got, (unsigned)w, (unsigned)h);
    return true;
}

// ---------------------------------------------------------------------------
#include <cJSON.h>
#include <mutex>

namespace {
std::mutex g_mutex;
std::vector<std::string> g_urls;
int g_interval_s = 300;
bool g_changed = true;

std::string ToJson(const std::vector<std::string>& urls) {
    cJSON* arr = cJSON_CreateArray();
    for (auto& u : urls) cJSON_AddItemToArray(arr, cJSON_CreateString(u.c_str()));
    char* txt = cJSON_PrintUnformatted(arr);
    std::string out = txt ? txt : "[]";
    if (txt) cJSON_free(txt);
    cJSON_Delete(arr);
    return out;
}

std::vector<std::string> FromJson(const std::string& json) {
    std::vector<std::string> urls;
    cJSON* arr = cJSON_Parse(json.c_str());
    if (cJSON_IsArray(arr)) {
        cJSON* it = nullptr;
        cJSON_ArrayForEach(it, arr) {
            if (cJSON_IsString(it) && it->valuestring[0]) urls.push_back(it->valuestring);
        }
    }
    if (arr) cJSON_Delete(arr);
    return urls;
}
}  // namespace

PhotoRotator& PhotoRotator::Instance() {
    static PhotoRotator rotator;
    return rotator;
}

void PhotoRotator::Start(RobotFaceDisplay* display) {
    display_ = display;
    {
        Settings robot("robot", false);
        std::lock_guard<std::mutex> lock(g_mutex);
        g_urls = FromJson(robot.GetString("photos", ""));
        if (g_urls.empty()) {   // older firmware kept a single wallpaper URL
            std::string one = robot.GetString("wall_url", "");
            if (!one.empty()) g_urls.push_back(one);
        }
        g_interval_s = robot.GetInt("photo_every", 300);
        g_changed = true;
    }
    TaskHandle_t handle = nullptr;
    // Stack in PSRAM: internal RAM is short and the Wi-Fi co-processor driver needs it
    // (this task only does HTTP and JSON, no flash writes).
    if (xTaskCreateWithCaps(TaskEntry, "photos", 10 * 1024, this, 2, &handle, MALLOC_CAP_SPIRAM) != pdPASS) {
        ESP_LOGE(TAG, "cannot start the photos task");
    }
    task_ = handle;
}

void PhotoRotator::SetPhotos(const std::vector<std::string>& urls, int interval_s) {
    if (interval_s < 30) interval_s = 30;
    if (interval_s > 86400) interval_s = 86400;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_urls = urls;
        g_interval_s = interval_s;
        g_changed = true;
    }
    {
        Settings robot("robot", true);
        robot.SetString("photos", ToJson(urls));
        robot.SetInt("photo_every", interval_s);
        robot.SetString("wall_url", "");
    }
    if (urls.empty() && display_ != nullptr) display_->SetWallpaper(nullptr, 0, 0);
    if (task_ != nullptr) xTaskNotifyGive((TaskHandle_t)task_);
}

void PhotoRotator::TaskEntry(void* arg) {
    static_cast<PhotoRotator*>(arg)->Loop();
}

void PhotoRotator::Loop() {
    size_t index = 0;
    while (true) {
        if (!WifiManager::GetInstance().IsConnected()) {
            vTaskDelay(pdMS_TO_TICKS(2000));
            continue;
        }
        std::string url;
        int wait_s;
        size_t count;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (g_changed) {
                index = 0;
                g_changed = false;
            }
            count = g_urls.size();
            if (count > 0) url = g_urls[index % count];
            wait_s = g_interval_s;
        }
        if (!url.empty()) {
            std::string err;
            if (!LoadWallpaper(url, display_, &err)) wait_s = 30;   // try the next one soon
            index++;
        }
        // one picture (or none): wait until the list changes; a slideshow: until the next photo
        TickType_t wait = (count <= 1 && !url.empty()) || count == 0 ? portMAX_DELAY : pdMS_TO_TICKS(wait_s * 1000);
        if (count == 1 && url.empty()) wait = pdMS_TO_TICKS(30000);
        ulTaskNotifyTake(pdTRUE, wait);
    }
}
