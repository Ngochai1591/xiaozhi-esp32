#include "face_detect_wrapper.h"

#include <esp_log.h>
#include <esp_partition.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

float FaceSimilarity(const std::vector<float>& a, const std::vector<float>& b) {
    if (a.empty() || a.size() != b.size()) return 0;
    float s = 0;
    for (size_t i = 0; i < a.size(); i++) s += a[i] * b[i];
    return s;
}

#if __has_include("human_face_detect.hpp")
#include "human_face_detect.hpp"
#if __has_include("human_face_recognition.hpp")
#include "human_face_recognition.hpp"
#define HAVE_FACE_FEAT 1
#endif

namespace {

// Head direction from the 5 landmarks, whatever their order: the two highest points are
// the eyes, the two lowest the mouth corners, the one left over the nose.
void HeadDirection(const std::vector<int>& kp, FaceBox& out) {
    out.frontal = true;   // no landmarks: do not hold the greeting back
    if (kp.size() < 10) return;
    struct P { int x, y; };
    P p[5];
    for (int i = 0; i < 5; i++) p[i] = {kp[2 * i], kp[2 * i + 1]};
    std::sort(p, p + 5, [](const P& a, const P& b) { return a.y < b.y; });
    float eye_mid = (p[0].x + p[1].x) / 2.0f;
    float eye_dist = (float)std::abs(p[0].x - p[1].x);
    if (eye_dist < 4) return;
    out.yaw = (p[2].x - eye_mid) / eye_dist;
    out.frontal = std::fabs(out.yaw) < 0.35f;
}

// Without the recognition model: a colour signature of the visitor (chroma histogram of
// the clothes below the face, or of the head when the body is out of frame). Tells two
// people apart when they dress differently; L2-normalised like an embedding.
void Signature(const uint8_t* data, int w, int h, FacePix pix, const std::vector<int>& box,
               std::vector<float>& out) {
    out.clear();
    if (pix != FacePix::kYuyv && pix != FacePix::kUyvy) return;
    int bw = box[2] - box[0], bh = box[3] - box[1];
    if (bw <= 4 || bh <= 4) return;
    int cx = (box[0] + box[2]) / 2;
    int x0 = cx - bw, x1 = cx + bw;
    int y0 = box[3] + bh / 3, y1 = box[3] + bh * 3 / 2;
    if (y1 > h) y1 = h;
    bool head_only = y1 - y0 < bh / 2;
    if (head_only) {   // body out of frame: the head with the hair
        x0 = box[0] - bw / 6; x1 = box[2] + bw / 6;
        y0 = box[1] - bh / 4; y1 = box[3];
    }
    x0 = std::max(0, x0) & ~1; x1 = std::min(w, x1);
    y0 = std::max(0, y0); y1 = std::min(h, y1);
    if (x1 - x0 < 8 || y1 - y0 < 8) return;
    constexpr int kBins = 8;
    float hist[kBins * kBins] = {};
    int n = 0;
    for (int y = y0; y < y1; y += 2) {
        const uint8_t* row = data + (size_t)y * w * 2;
        for (int x = x0; x + 1 < x1; x += 4) {   // one YUYV/UYVY pair every 4 pixels
            const uint8_t* p = row + x * 2;
            int u = pix == FacePix::kYuyv ? p[1] : p[0];
            int v = pix == FacePix::kYuyv ? p[3] : p[2];
            hist[(u * kBins / 256) * kBins + v * kBins / 256] += 1;
            n++;
        }
    }
    if (n < 16) return;
    out.assign(hist, hist + kBins * kBins);
    float norm = 0;
    for (float x : out) norm += x * x;
    norm = std::sqrt(norm);
    for (float& x : out) x /= norm;
    if (head_only) out.push_back(0);   // another length: never compared with a body signature
}

}  // namespace

bool FaceDetectAvailable() { return true; }

#ifdef HAVE_FACE_FEAT
// The model sits in the "human_face_feat" partition, written only by a full flash. A
// device that got this app over the air may still have the old partition table (no such
// partition) or an empty one: then colour signatures are used and the model is never
// loaded (loading it from nothing would crash).
//
// Probing the partition and loading the model touch the flash, which a task whose stack
// is in PSRAM (the presence task) must not do: FaceFeatPrepare() runs both at boot on the
// main task; FaceFeatAvailable() only reports the result.
namespace {
int g_feat_present = 0;              // set once by FaceFeatPrepare()
HumanFaceFeat* g_feat_model = nullptr;
}  // namespace

void FaceFeatPrepare() {
    static bool done = false;
    if (done) return;
    done = true;
    const esp_partition_t* p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                                        ESP_PARTITION_SUBTYPE_ANY, "human_face_feat");
    uint8_t head[16];
    bool present = false;
    if (p != nullptr && esp_partition_read(p, 0, head, sizeof(head)) == ESP_OK) {
        for (uint8_t b : head) {
            if (b != 0xFF) {
                present = true;
                break;
            }
        }
    }
    if (present) {
        g_feat_model = new HumanFaceFeat(static_cast<HumanFaceFeat::model_type_t>(CONFIG_DEFAULT_HUMAN_FACE_FEAT_MODEL),
                                         false);   // load now, here
        g_feat_present = 1;
    }
    ESP_LOGI("FaceFeat", "face recognition model %s", present ? "found and loaded" : "missing: colour signatures");
}

bool FaceFeatAvailable() { return g_feat_present == 1; }
#else
bool FaceFeatAvailable() { return false; }
void FaceFeatPrepare() {}
#endif

bool FaceDetectLargest(const uint8_t* data, uint16_t width, uint16_t height, FacePix pix,
                       float min_score, FaceBox& out, std::vector<float>* feat) {
    static HumanFaceDetect* detector = new HumanFaceDetect();
    dl::image::pix_type_t type;
    switch (pix) {
        case FacePix::kYuyv: type = dl::image::DL_IMAGE_PIX_TYPE_YUYV; break;
        case FacePix::kUyvy: type = dl::image::DL_IMAGE_PIX_TYPE_UYVY; break;
        case FacePix::kRgb565Le: type = dl::image::DL_IMAGE_PIX_TYPE_RGB565LE; break;
        case FacePix::kRgb565Be: type = dl::image::DL_IMAGE_PIX_TYPE_RGB565BE; break;
        case FacePix::kRgb888: type = dl::image::DL_IMAGE_PIX_TYPE_RGB888; break;
        default: type = dl::image::DL_IMAGE_PIX_TYPE_GRAY; break;
    }
    dl::image::img_t img = {.data = const_cast<uint8_t*>(data),
                            .width = width,
                            .height = height,
                            .pix_type = type};
    auto& results = detector->run(img);
    out = FaceBox();
    if (feat) feat->clear();
    const dl::detect::result_t* best = nullptr;
    for (const auto& r : results) {
        if (r.box.size() < 4 || r.score < min_score) continue;
        out.faces++;
        float bw = (float)(r.box[2] - r.box[0]) / width;
        if (bw > out.width) {
            out.width = bw;
            out.score = r.score;
            out.cx = (r.box[0] + r.box[2]) / 2.0f / width;
            out.cy = (r.box[1] + r.box[3]) / 2.0f / height;
            best = &r;
        }
    }
    if (best == nullptr) return false;
    HeadDirection(best->keypoint, out);
#ifdef HAVE_FACE_FEAT
    if (feat && best->keypoint.size() >= 10 && FaceFeatAvailable()) {
        dl::TensorBase* t = g_feat_model->run(img, best->keypoint);
        if (t != nullptr && t->size > 0 && (size_t)t->get_bytes() == (size_t)t->size * sizeof(float)) {
            const float* f = static_cast<const float*>(t->data);
            feat->assign(f, f + t->size);
            float n = 0;
            for (float v : *feat) n += v * v;
            n = std::sqrt(n);
            if (n > 1e-6f) {
                for (float& v : *feat) v /= n;
            } else {
                feat->clear();
            }
        }
    }
#endif
    if (feat && feat->empty()) Signature(data, width, height, pix, best->box, *feat);
    return true;
}

#else

bool FaceDetectAvailable() { return false; }
bool FaceFeatAvailable() { return false; }
void FaceFeatPrepare() {}

bool FaceDetectLargest(const uint8_t*, uint16_t, uint16_t, FacePix, float, FaceBox&, std::vector<float>* feat) {
    if (feat) feat->clear();
    return false;
}

#endif
