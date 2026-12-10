#include "presence_detector.h"
#include "robot_profile.h"
#include "quick_state.h"

#include "application.h"
#include "config.h"
#include "esp_video.h"
#include "robot_face_display.h"

#include <esp_heap_caps.h>
#include <cmath>
#include <cstdio>
#include <vector>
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
    BaseType_t ok = xTaskCreatePinnedToCoreWithCaps(TaskEntry, "presence", 32 * 1024, this, 2, nullptr, 1,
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

bool PresenceDetector::LookedWithin(uint32_t ms) const {
    int64_t t = last_look_ms_.load();
    return t != 0 && NowMs() - t <= (int64_t)ms;
}

void PresenceDetector::Notify(const char* event, int visit, bool looking, int faces) {
    char buf[200];
    snprintf(buf, sizeof(buf),
             R"({"jsonrpc":"2.0","method":"notifications/visitor","params":{"event":"%s","visit":%d,"looking":%s,"faces":%d}})",
             event, visit, looking ? "true" : "false", faces);
    ESP_LOGI(TAG, "visitor %s (visit %d)", event, visit);
    Application::GetInstance().SendMcpMessage(buf);
}

struct PresenceDetector::Visit {
    bool active = false;
    int id = 0;
    std::vector<float> feat;     // running average embedding of this visitor (RAM only)
    int64_t first_seen = 0, last_seen = 0, last_feat = 0, last_look = 0;
    int mismatch = 0;            // embeddings in a row that look like someone else
    int64_t back_at = 0;         // face seen again after a gap (someone may have taken the place)
    bool greeted = false;
    bool after_switch = false;   // took over from the previous visitor: greet once the old chat ends
};

void PresenceDetector::Loop() {
    auto& app = Application::GetInstance();

    Visit v;
    int next_id = 1;
    int64_t last_log = 0, last_voice = 0;
    int64_t listening_since = 0, last_activity = 0, last_face = 0;
    int64_t look_listen_since = 0;
    bool warned_format = false;

    bool switched = false;
    auto end_visit = [&](const char* why, bool looking, int faces) {
        if (!v.active) return;
        Notify(why, v.id, looking, faces);
        auto st = app.GetDeviceState();
        if (st == kDeviceStateListening || st == kDeviceStateSpeaking || st == kDeviceStateConnecting) {
            ESP_LOGI(TAG, "ending the conversation of visit %d (%s)", v.id, why);
            display_->RequestEndChat();
        }
        v = Visit();
        display_->LookAt(0, 0);
    };

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(PRESENCE_INTERVAL_MS));

        auto state = app.GetDeviceState();
        if (state != kDeviceStateIdle && state != kDeviceStateListening &&
            state != kDeviceStateSpeaking && state != kDeviceStateConnecting) {
            continue;  // booting, Wi-Fi setup, activation, upgrade...
        }

        // The camera only watches while the assistant app is open, the screen is on, the
        // "Camera" quick setting is on and the robot stands upright (lying on its side the
        // detector misses the sideways faces).
        bool watch = !QuickState::Get().camera_off.load() && display_->AssistantOpen() && !display_->IsLandscape();
        watching_ = watch;
        if (!watch) {
            if (v.active) {
                Notify("left", v.id, false, 0);
                v = Visit();
                display_->LookAt(0, 0);
            }
            listening_since = 0;
            continue;
        }

        int64_t now = NowMs();
        // An embedding every PRESENCE_FEAT_EVERY_MS, and every frame while it is unclear
        // whether this is still the same person.
        bool want_feat = !v.active || v.feat.empty() || v.mismatch > 0 ||
                         now - v.last_feat >= PRESENCE_FEAT_EVERY_MS || now - v.last_seen > 1000;
        bool found = false;
        FaceBox face;
        std::vector<float> feat;
        int64_t t0 = now;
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
            FaceDetectLargest(data, w, h, pix, PRESENCE_MIN_SCORE, face, want_feat ? &feat : nullptr);
            found = face.width >= PRESENCE_MIN_FACE_WIDTH;
        });
        now = NowMs();
        if (!found) feat.clear();

        if (now - last_log > 5000) {
            last_log = now;
            ESP_LOGI(TAG, "detect %lld ms, face %.2f score %.2f yaw %.2f faces %d, visit %d greeted=%d",
                     now - t0, face.width, face.score, face.yaw, face.faces, v.active ? v.id : 0, v.greeted);
        }

        if (state == kDeviceStateListening && app.IsVoiceDetected()) last_voice = now;
        bool talking = state == kDeviceStateListening || state == kDeviceStateSpeaking ||
                       state == kDeviceStateConnecting;

        if (found) {
            if (face.frontal) last_look_ms_ = now;

            if (v.active && now - v.last_seen > PRESENCE_GAP_MS) v.back_at = now;

            // Still the same person? (signature similarity below same_person, several times in a row)
            // Only on good views (looking at the robot, close enough): a turned or tilted head
            // gives a poor embedding. During a conversation a swap is only believed right after
            // a gap in view (people do not swap places in front of the camera without one),
            // or after many clear mismatches.
            bool good_view = face.frontal && face.width >= PRESENCE_MIN_FACE_WIDTH * 1.3f;
            if (v.active && !feat.empty() && good_view) {
                if (v.feat.empty() || v.feat.size() != feat.size()) {
                    v.feat = feat;   // first one, or another kind (body came into view): start over
                    v.mismatch = 0;
                } else {
                    float sim = FaceSimilarity(v.feat, feat);
                    // face embeddings are long (hundreds of values), colour signatures 64/65
                    float same_person = feat.size() > 100 ? PRESENCE_SAME_PERSON : PRESENCE_SAME_LOOK;
                    bool after_gap = v.back_at != 0 && now - v.back_at < 5000;
                    int needed = (!talking || after_gap) ? PRESENCE_SWITCH_FRAMES : PRESENCE_SWITCH_FRAMES_TALKING;
                    if (sim < same_person) {
                        v.mismatch++;
                        ESP_LOGI(TAG, "visit %d: different face? similarity %.2f (%d/%d)", v.id, sim, v.mismatch, needed);
                        if (v.mismatch >= needed) {
                            end_visit("switched", face.frontal, face.faces);
                            switched = true;
                        }
                    } else {
                        v.mismatch = 0;
                        // follow slow changes (light, angle): running average, normalised again
                        float n = 0;
                        for (size_t i = 0; i < v.feat.size(); i++) {
                            v.feat[i] = 0.8f * v.feat[i] + 0.2f * feat[i];
                            n += v.feat[i] * v.feat[i];
                        }
                        n = sqrtf(n);
                        if (n > 1e-6f) for (float& x : v.feat) x /= n;
                    }
                }
                v.last_feat = now;
            }

            if (!v.active) {
                v.active = true;
                v.id = next_id++;
                v.first_seen = now;
                v.feat = feat;
                v.last_feat = now;
                // Someone who walks up while a conversation is going on was greeted by it,
                // unless they took the place of the person that conversation was with.
                v.after_switch = switched;
                v.greeted = talking && !switched;
                switched = false;
                ESP_LOGI(TAG, "visit %d: visitor arrived (face %.2f, looking %d)", v.id, face.width, face.frontal);
                Notify("arrived", v.id, face.frontal, face.faces);
            }
            v.last_seen = now;
            if (face.frontal) v.last_look = now;

            float gx = (face.cx - 0.5f) * 2.0f;
            float gy = (face.cy - 0.5f) * 2.0f;
#if PRESENCE_MIRROR_X
            gx = -gx;
#endif
            display_->LookAt(gx, gy);

            // Greet once per visit, when the visitor stays and looks at the robot.
            if (!v.greeted && now - v.first_seen >= PRESENCE_DWELL_MS && face.frontal &&
                state == kDeviceStateIdle && RobotProfileStore::Instance().greet() &&
                !display_->IsSleeping() && !QuickState::Get().dnd.load() && display_->AssistantOpen()) {
                v.greeted = true;
                ESP_LOGI(TAG, "visit %d: greeting", v.id);
                app.WakeWordInvoke(PRESENCE_VISITOR_TEXT);
            }
            if (talking && !v.after_switch) v.greeted = true;
            if (!talking) v.after_switch = false;
        } else if (v.active) {
            int64_t gone = now - v.last_seen;
            if (gone > 1500) display_->LookAt(0, 0);
            // Gone: a few seconds without a face; a bit longer while the visitor still speaks
            // (looking down at a paper, turning to a companion); never more than the hard limit.
            // while the robot speaks, people look away: only the hard limit then
            bool listening = state == kDeviceStateListening;
            bool left = (!talking && gone > PRESENCE_LEAVE_MS) ||
                        (listening && gone > PRESENCE_LEAVE_TALKING_MS && now - last_voice > 4000) ||
                        gone > PRESENCE_LEAVE_HARD_MS;
            if (left) {
                ESP_LOGI(TAG, "visit %d: nobody in view for %lld ms", v.id, gone);
                end_visit("left", false, 0);
            }
        }

        // "Chỉ nghe khi có người nhìn" (crowded or noisy places): while listening, nobody
        // looking at the robot for a few seconds ends the conversation, even if the noise
        // keeps the voice detector on.
        if (state == kDeviceStateListening && QuickState::Get().look_to_talk.load()) {
            if (look_listen_since == 0) look_listen_since = now;
            int64_t looked = last_look_ms_.load();
            int64_t ref = looked > look_listen_since ? looked : look_listen_since;
            if (now - ref > PRESENCE_LOOK_LISTEN_MS) {
                ESP_LOGI(TAG, "listening but nobody looks at the robot: ending the conversation");
                look_listen_since = 0;
                display_->RequestEndChat();
            }
        } else {
            look_listen_since = 0;
        }

        // A conversation without a visit (wake word, tap to talk) that nobody follows any
        // more: the old rule, so the next person starts a fresh session.
        if (state == kDeviceStateListening && !v.active) {
            if (listening_since == 0) {
                listening_since = now;
                last_activity = now;
                last_face = now;
            }
            bool voice = app.IsVoiceDetected();
            if (found) last_face = now;
            if (found || voice) last_activity = now;
            bool quiet_and_gone = now - last_activity > PRESENCE_ABANDON_MS;
            bool gone_too_long = now - last_face > PRESENCE_ABANDON_HARD_MS;
            if (quiet_and_gone || gone_too_long) {
                ESP_LOGI(TAG, "nobody in front of the robot (%s), ending the conversation",
                         quiet_and_gone ? "quiet" : "no face");
                listening_since = 0;
                display_->RequestEndChat();
            }
        } else {
            listening_since = 0;
        }
    }
}
