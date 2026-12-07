#pragma once

#include <string>
#include <vector>

class RobotFaceDisplay;

// Download a JPEG from `url`, decode it and hand it to the home screen as wallpaper.
// Runs the network and the decoder on the calling task (not the LVGL task).
bool LoadWallpaper(const std::string& url, RobotFaceDisplay* display, std::string* error);

// Home screen photos: one picture, or a slideshow that changes every `interval_s`.
// The list is kept in NVS and restored after a reboot (once Wi-Fi is up).
class PhotoRotator {
public:
    static PhotoRotator& Instance();
    void Start(RobotFaceDisplay* display);
    // Empty list removes the wallpaper. interval_s is clamped to 30 s .. 24 h.
    void SetPhotos(const std::vector<std::string>& urls, int interval_s);

private:
    static void TaskEntry(void* arg);
    void Loop();
    RobotFaceDisplay* display_ = nullptr;
    void* task_ = nullptr;
};
