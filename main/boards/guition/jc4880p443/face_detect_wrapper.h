// Thin wrapper around ESP-DL's HumanFaceDetect. Kept in its own translation unit:
// ESP-DL and esp_video both define the V4L2_PIX_FMT_* macros, so the two headers
// cannot be included together.
#pragma once

#include <cstdint>

enum class FacePix { kYuyv, kUyvy, kRgb565Le, kRgb565Be, kRgb888, kGray };

struct FaceBox {
    float cx = 0.5f;     // centre, 0..1 of the frame
    float cy = 0.5f;
    float width = 0;     // box width / frame width
    float score = 0;
};

// False when the face detection component is not part of the build.
bool FaceDetectAvailable();
// Runs detection and returns the largest face with score >= min_score.
bool FaceDetectLargest(const uint8_t* data, uint16_t width, uint16_t height, FacePix pix,
                       float min_score, FaceBox& out);
