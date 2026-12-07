#pragma once

#include <string>

class RobotFaceDisplay;

// Download a JPEG from `url`, decode it and hand it to the home screen as wallpaper.
// Runs the network and the decoder on the calling task (not the LVGL task).
bool LoadWallpaper(const std::string& url, RobotFaceDisplay* display, std::string* error);
// At boot: once Wi-Fi is up, load the wallpaper saved by self.home.set_wallpaper.
void StartWallpaperRestore(RobotFaceDisplay* display);
