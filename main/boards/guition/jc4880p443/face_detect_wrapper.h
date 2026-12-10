// Thin wrapper around ESP-DL's HumanFaceDetect and HumanFaceFeat. Kept in its own
// translation unit: ESP-DL and esp_video both define the V4L2_PIX_FMT_* macros, so the
// two headers cannot be included together.
#pragma once

#include <cstdint>
#include <vector>

enum class FacePix { kYuyv, kUyvy, kRgb565Le, kRgb565Be, kRgb888, kGray };

struct FaceBox {
    float cx = 0.5f;     // centre, 0..1 of the frame
    float cy = 0.5f;
    float width = 0;     // box width / frame width
    float score = 0;
    float yaw = 0;       // nose offset from the middle of the eyes / eye distance (0 = facing us)
    bool frontal = false;   // looking roughly at the robot
    int faces = 0;       // faces found in the frame (any size)
};

// False when the face detection component is not part of the build.
bool FaceDetectAvailable();
// True when signatures are face embeddings (ESP-DL human_face_recognition), false when
// they are colour signatures.
bool FaceFeatAvailable();
// Probe the model partition and load the model. Touches the flash: call it once at boot
// from a task whose stack is in internal RAM (not from the presence task).
void FaceFeatPrepare();
// Runs detection and returns the largest face with score >= min_score. With `feat`, also
// fills an L2-normalised signature of that visitor: a face embedding when the ESP-DL
// recognition component is built in (about 80 ms more), otherwise a colour signature of
// the clothes (or the head). It only tells whether two looks are the same person; it is
// never stored. Empty on failure.
bool FaceDetectLargest(const uint8_t* data, uint16_t width, uint16_t height, FacePix pix,
                       float min_score, FaceBox& out, std::vector<float>* feat = nullptr);
// Cosine similarity of two embeddings (1 = same face, around 0 = different people).
float FaceSimilarity(const std::vector<float>& a, const std::vector<float>& b);
