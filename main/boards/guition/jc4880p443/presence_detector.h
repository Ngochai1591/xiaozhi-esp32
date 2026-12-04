// Notices a visitor in front of the receptionist and starts the greeting.
// Face *detection* runs on the chip (ESP-DL); no image leaves the board here.
// When someone stays in front of the screen, the device opens a conversation
// with a short text event; the server then takes one photo through the normal
// camera tool to recognise returning patients.
#pragma once

class EspVideo;
class RobotFaceDisplay;

class PresenceDetector {
public:
    PresenceDetector(EspVideo* camera, RobotFaceDisplay* display);
    // Returns false when face detection is not built in.
    bool Start();

private:
    static void TaskEntry(void* arg);
    void Loop();

    EspVideo* camera_;
    RobotFaceDisplay* display_;
};
