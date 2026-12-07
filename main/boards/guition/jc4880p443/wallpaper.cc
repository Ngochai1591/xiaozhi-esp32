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

void StartWallpaperRestore(RobotFaceDisplay* display) {
    std::string url;
    {
        Settings robot("robot", false);
        url = robot.GetString("wall_url", "");
    }
    if (url.empty() || display == nullptr) return;
    struct Args { RobotFaceDisplay* display; std::string url; };
    auto* args = new Args{display, url};
    xTaskCreate([](void* p) {
        auto* a = static_cast<Args*>(p);
        for (int i = 0; i < 120 && !WifiManager::GetInstance().IsConnected(); i++) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
        vTaskDelay(pdMS_TO_TICKS(5000));   // let the server connection settle first
        if (WifiManager::GetInstance().IsConnected()) {
            std::string err;
            LoadWallpaper(a->url, a->display, &err);
        }
        delete a;
        vTaskDelete(nullptr);
    }, "wallpaper", 8192, args, 2, nullptr);
}
