#include "presence_detector.h"
#include "robot_profile.h"
#include "quick_state.h"

#include "application.h"
#include "config.h"
#include "esp_video.h"
#include "robot_face_display.h"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "face_detect_wrapper.h"

#define TAG "Presence"

PresenceDetector::PresenceDetector(EspVideo* camera, RobotFaceDisplay* display)
    : camera_(camera), display_(display) {}

bool PresenceDetector::Start() {
    if (!FaceDetectAvailable()) {
        ESP_LOGW(TAG, "human_face_detect component not available; presence greeting disabled");
        return false;
    }
    if (camera_ == nullptr) {
        return false;
    }
    // Stack in PSRAM: internal RAM is kept for the Wi-Fi co-processor driver's DMA
    // buffers. This task grabs frames and runs the detector; it never writes flash.
    BaseType_t ok = xTaskCreatePinnedToCoreWithCaps(TaskEntry, "presence", 12 * 1024, this, 2, nullptr, 1,
                                                    MALLOC_CAP_SPIRAM);
    if (ok != pdPASS) ESP_LOGE(TAG, "cannot start the presence task");
    return ok == pdPASS;
}

void PresenceDetector::TaskEntry(void* arg) {
    static_cast<PresenceDetector*>(arg)->Loop();   // never returns
    vTaskSuspend(nullptr);
}

namespace {

bool ToFacePix(v4l2_pix_fmt_t fmt, FacePix& out) {
    switch (fmt) {
        case V4L2_PIX_FMT_YUYV:
        case V4L2_PIX_FMT_YUV422P:  // esp_video reports packed YUYV with this code
            out = FacePix::kYuyv;
            return true;
        case V4L2_PIX_FMT_UYVY:
            out = FacePix::kUyvy;
            return true;
        case V4L2_PIX_FMT_RGB565:
            out = FacePix::kRgb565Le;
            return true;
        case V4L2_PIX_FMT_RGB565X:
            out = FacePix::kRgb565Be;
            return true;
        case V4L2_PIX_FMT_RGB24:
            out = FacePix::kRgb888;
            return true;
        case V4L2_PIX_FMT_GREY:
            out = FacePix::kGray;
            return true;
        default:
            return false;
    }
}

int64_t NowMs() { return esp_timer_get_time() / 1000; }

}  // namespace

void PresenceDetector::Loop() {
    auto& app = Application::GetInstance();

    bool present = false;   // someone is (or was just) in front of the robot
    bool greeted = false;   // greeting already started for this visit
    int64_t first_seen = 0, last_seen = 0, last_log = 0;
    int64_t listening_since = 0, last_activity = 0, last_face = 0, last_listen_log = 0;
    bool warned_format = false;

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(PRESENCE_INTERVAL_MS));

        auto state = app.GetDeviceState();
        if (state != kDeviceStateIdle && state != kDeviceStateListening &&
            state != kDeviceStateSpeaking && state != kDeviceStateConnecting) {
            continue;  // booting, Wi-Fi setup, activation, upgrade...
        }

        // Lying on its side the camera sees faces sideways and the detector misses
        // them: no presence detection in landscape.
        if (display_->IsLandscape()) {
            continue;
        }
        // The camera only watches while the assistant app is open, the screen is on and
        // the "Camera" quick setting is on.
        if (QuickState::Get().camera_off.load() || !display_->AssistantOpen()) {
            if (present) {
                present = false;
                greeted = false;
                display_->LookAt(0, 0);
            }
            listening_since = 0;
            continue;
        }

        bool found = false;
        float cx = 0.5f, cy = 0.5f, size = 0, score = 0;
        int64_t t0 = NowMs();
        camera_->GrabFrame([&](const uint8_t* data, size_t len, uint16_t w, uint16_t h,
                               v4l2_pix_fmt_t fmt) {
            FacePix pix;
            if (!ToFacePix(fmt, pix)) {
                if (!warned_format) {
                    ESP_LOGW(TAG, "unsupported camera format 0x%08lx", (unsigned long)fmt);
                    warned_format = true;
                }
                return;
            }
            FaceBox face;
            if (FaceDetectLargest(data, w, h, pix, PRESENCE_MIN_SCORE, face)) {
                size = face.width;
                score = face.score;
                cx = face.cx;
                cy = face.cy;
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

            if (!greeted && now - first_seen >= PRESENCE_DWELL_MS && state == kDeviceStateIdle &&
                RobotProfileStore::Instance().greet() && !display_->IsSleeping() &&
                !QuickState::Get().dnd.load() &&
                display_->AssistantOpen()) {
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
        // The visitor walked away while the robot listens: end this conversation so the
        // next person starts a fresh session (and the server does not wait 120 s).
        if (state == kDeviceStateListening) {
            if (listening_since == 0) {
                listening_since = now;
                last_activity = now;
                last_face = now;
            }
            bool voice = app.IsVoiceDetected();
            if (found) {
                last_face = now;
            }
            if (found || voice) {
                last_activity = now;
            }
            if (now - last_listen_log > 3000) {
                last_listen_log = now;
                ESP_LOGI(TAG, "listening: face %lld ms ago, voice=%d", now - last_face, voice);
            }
            // The VAD flag only changes on edges, so background noise can keep it "on" for
            // good. Nobody in view for PRESENCE_ABANDON_HARD_MS ends the chat even then.
            bool quiet_and_gone = now - last_activity > PRESENCE_ABANDON_MS;
            bool gone_too_long = now - last_face > PRESENCE_ABANDON_HARD_MS;
            if (quiet_and_gone || gone_too_long) {
                ESP_LOGI(TAG, "nobody in front of the robot (%s), ending the conversation",
                         quiet_and_gone ? "quiet" : "no face");
                listening_since = 0;
                // Re-check on the main task: toggling from idle would start a new chat.
                app.Schedule([&app]() {
                    if (app.GetDeviceState() == kDeviceStateListening) {
                        app.ToggleChatState();
                    }
                });
            }
        } else {
            listening_since = 0;
        }

        // Someone who walks up while a conversation is going on was greeted by it.
        if (present && state != kDeviceStateIdle) {
            greeted = true;
        }
    }
}
