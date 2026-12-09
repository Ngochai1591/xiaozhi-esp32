#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <atomic>
#include <functional>
#include <string>

// Looks for a new firmware on the OTA server every 30 minutes while nobody uses the
// robot, and right away from the power menu ("Cập nhật phần mềm"). Each check also tells
// the server how the device is doing (the board JSON carries uptime, memory, last reset).
class UpdateChecker {
public:
    using Notify = std::function<void(const std::string& title, const std::string& text)>;
    static UpdateChecker& Instance();
    // can_auto: may an automatic check (and update) start now?
    void Start(std::function<bool()> can_auto, Notify notify);
    void CheckNow();   // any task

private:
    static void TaskEntry(void* arg);
    void Run();
    void Check(bool manual);

    TaskHandle_t task_ = nullptr;
    std::function<bool()> can_auto_;
    Notify notify_;
    std::atomic<bool> manual_{false};
};
