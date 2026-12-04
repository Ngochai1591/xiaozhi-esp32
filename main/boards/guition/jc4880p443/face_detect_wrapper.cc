#include "face_detect_wrapper.h"

#if __has_include("human_face_detect.hpp")
#include "human_face_detect.hpp"

bool FaceDetectAvailable() { return true; }

bool FaceDetectLargest(const uint8_t* data, uint16_t width, uint16_t height, FacePix pix,
                       float min_score, FaceBox& out) {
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
    bool found = false;
    out = FaceBox();
    for (const auto& r : results) {
        if (r.box.size() < 4 || r.score < min_score) continue;
        float bw = (float)(r.box[2] - r.box[0]) / width;
        if (bw > out.width) {
            out.width = bw;
            out.score = r.score;
            out.cx = (r.box[0] + r.box[2]) / 2.0f / width;
            out.cy = (r.box[1] + r.box[3]) / 2.0f / height;
            found = true;
        }
    }
    return found;
}

#else

bool FaceDetectAvailable() { return false; }

bool FaceDetectLargest(const uint8_t*, uint16_t, uint16_t, FacePix, float, FaceBox&) {
    return false;
}

#endif
