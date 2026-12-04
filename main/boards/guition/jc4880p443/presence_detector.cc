#include "presence_detector.h"

#include "application.h"
#include "config.h"
#include "esp_video.h"
#include "robot_face_display.h"

#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#if __has_include("human_face_detect.hpp")
#include "human_face_detect.hpp"
#include "linux/videodev2.h"
#define HAVE_FACE_DETECT 1
#endif

#define TAG "Presence"

PresenceDetector::PresenceDetector(EspVideo* camera, RobotFaceDisplay* display)
    : camera_(camera), display_(display) {}

bool PresenceDetector::Start() {
#ifdef HAVE_FACE_DETECT
    if (camera_ == nullptr) {
        return false;
    }
    BaseType_t ok = xTaskCreatePinnedToCore(TaskEntry, "presence", 12 * 1024, this, 2, nullptr, 1);
    return ok == pdPASS;
#else
    ESP_LOGW(TAG, "human_face_detect component not available; presence greeting disabled");
    return false;
#endif
}

void PresenceDetector::TaskEntry(void* arg) {
    static_cast<PresenceDetector*>(arg)->Loop();
    vTaskDelete(nullptr);
}

#ifdef HAVE_FACE_DETECT
namespace {

bool ToDlPixType(v4l2_pix_fmt_t fmt, dl::image::pix_type_t& out) {
    switch (fmt) {
        case V4L2_PIX_FMT_YUYV:
        case V4L2_PIX_FMT_YUV422P:  // esp_video reports packed YUYV with this code
            out = dl::image::DL_IMAGE_PIX_TYPE_YUYV;
            return true;
        case V4L2_PIX_FMT_UYVY:
            out = dl::image::DL_IMAGE_PIX_TYPE_UYVY;
            return true;
        case V4L2_PIX_FMT_RGB565:
            out = dl::image::DL_IMAGE_PIX_TYPE_RGB565LE;
            return true;
        case V4L2_PIX_FMT_RGB565X:
            out = dl::image::DL_IMAGE_PIX_TYPE_RGB565BE;
            return true;
        case V4L2_PIX_FMT_RGB24:
            out = dl::image::DL_IMAGE_PIX_TYPE_RGB888;
            return true;
        case V4L2_PIX_FMT_GREY:
            out = dl::image::DL_IMAGE_PIX_TYPE_GRAY;
            return true;
        default:
            return false;
    }
}

int64_t NowMs() { return esp_timer_get_time() / 1000; }

}  // namespace
#endif

void PresenceDetector::Loop() {
#ifdef HAVE_FACE_DETECT
    auto* detector = new HumanFaceDetect();
    auto& app = Application::GetInstance();

    bool present = false;   // someone is (or was just) in front of the robot
    bool greeted = false;   // greeting already started for this visit
    int64_t first_seen = 0, last_seen = 0, last_log = 0;
    bool warned_format = false;

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(PRESENCE_INTERVAL_MS));

        auto state = app.GetDeviceState();
        if (state != kDeviceStateIdle && state != kDeviceStateListening &&
            state != kDeviceStateSpeaking && state != kDeviceStateConnecting) {
            continue;  // booting, Wi-Fi setup, activation, upgrade...
        }

        bool found = false;
        float cx = 0.5f, cy = 0.5f, size = 0, score = 0;
        int64_t t0 = NowMs();
        camera_->GrabFrame([&](const uint8_t* data, size_t len, uint16_t w, uint16_t h,
                               v4l2_pix_fmt_t fmt) {
            dl::image::pix_type_t pix;
            if (!ToDlPixType(fmt, pix)) {
                if (!warned_format) {
                    ESP_LOGW(TAG, "unsupported camera format 0x%08lx", (unsigned long)fmt);
                    warned_format = true;
                }
                return;
            }
            dl::image::img_t img = {.data = const_cast<uint8_t*>(data),
                                    .width = w,
                                    .height = h,
                                    .pix_type = pix};
            auto& results = detector->run(img);
            for (const auto& r : results) {
                if (r.box.size() < 4 || r.score < PRESENCE_MIN_SCORE) continue;
                float bw = (float)(r.box[2] - r.box[0]) / w;
                if (bw > size) {
                    size = bw;
                    score = r.score;
                    cx = (r.box[0] + r.box[2]) / 2.0f / w;
                    cy = (r.box[1] + r.box[3]) / 2.0f / h;
                }
            }
            found = size >= PRESENCE_MIN_FACE_WIDTH;
        });
        int64_t now = NowMs();

        if (now - last_log > 5000) {
            last_log = now;
            ESP_LOGI(TAG, "detect %lld ms, face width %.2f score %.2f, present=%d greeted=%d",
                     now - t0, size, score, present, greeted);
        }

        if (found) {
            if (!present) {
                present = true;
                first_seen = now;
                ESP_LOGI(TAG, "visitor arrived (face width %.2f)", size);
            }
            last_seen = now;
            float gx = (cx - 0.5f) * 2.0f;
            float gy = (cy - 0.5f) * 2.0f;
#if PRESENCE_MIRROR_X
            gx = -gx;
#endif
            display_->LookAt(gx, gy);

            if (!greeted && now - first_seen >= PRESENCE_DWELL_MS && state == kDeviceStateIdle) {
                greeted = true;
                ESP_LOGI(TAG, "greeting visitor");
                app.WakeWordInvoke(PRESENCE_VISITOR_TEXT);
            }
        } else if (present) {
            if (now - last_seen > 1500) {
                display_->LookAt(0, 0);
            }
            if (now - last_seen > PRESENCE_LEAVE_MS) {
                present = false;
                greeted = false;
                ESP_LOGI(TAG, "visitor left");
            }
        }
        // Someone who walks up while a conversation is going on was greeted by it.
        if (present && state != kDeviceStateIdle) {
            greeted = true;
        }
    }
#endif
}
