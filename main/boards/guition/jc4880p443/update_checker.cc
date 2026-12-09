#include "update_checker.h"

#include "application.h"
#include "ota.h"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>

#define TAG "UpdateCheck"

namespace {
constexpr int64_t kEveryUs = 30LL * 60 * 1000000;   // automatic check
constexpr int64_t kFirstUs = 30LL * 60 * 1000000;   // the boot check already ran
}

UpdateChecker& UpdateChecker::Instance() {
    static UpdateChecker instance;
    return instance;
}

void UpdateChecker::Start(std::function<bool()> can_auto, Notify notify) {
    if (task_ != nullptr) return;
    can_auto_ = std::move(can_auto);
    notify_ = std::move(notify);
    // TLS needs a deep stack; keep it in PSRAM (esp_hosted needs the internal RAM)
    if (xTaskCreateWithCaps(TaskEntry, "update_chk", 12 * 1024, this, 2, &task_, MALLOC_CAP_SPIRAM) != pdPASS) {
        ESP_LOGE(TAG, "task not started");
        task_ = nullptr;
    }
}

void UpdateChecker::CheckNow() {
    manual_ = true;
    if (task_ != nullptr) xTaskNotifyGive(task_);
}

void UpdateChecker::TaskEntry(void* arg) {
    static_cast<UpdateChecker*>(arg)->Run();
}

void UpdateChecker::Run() {
    int64_t next = esp_timer_get_time() + kFirstUs;
    while (true) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(60 * 1000));
        if (manual_.exchange(false)) {
            Check(true);
            next = esp_timer_get_time() + kEveryUs;
            continue;
        }
        if (esp_timer_get_time() < next) continue;
        if (can_auto_ && !can_auto_()) continue;   // try again next minute
        Check(false);
        next = esp_timer_get_time() + kEveryUs;
    }
}

void UpdateChecker::Check(bool manual) {
    auto& app = Application::GetInstance();
    if (app.GetDeviceState() != kDeviceStateIdle) {
        if (manual && notify_) notify_("Cập nhật phần mềm", "Robot đang bận, thử lại sau");
        return;
    }
    ESP_LOGI(TAG, "%s check", manual ? "manual" : "periodic");
    Ota ota;
    auto result = ota.CheckVersion();
    if (!result) {
        ESP_LOGW(TAG, "check failed: %s", result.error().ToString().c_str());
        if (manual && notify_) notify_("Cập nhật phần mềm", "Không kết nối được máy chủ cập nhật");
        return;
    }
    if (!ota.HasNewVersion()) {
        ESP_LOGI(TAG, "up to date (%s)", ota.GetCurrentVersion().c_str());
        if (manual && notify_) notify_("Cập nhật phần mềm", "Đã là bản mới nhất (" + ota.GetCurrentVersion() + ")");
        return;
    }
    std::string url = ota.GetFirmwareUrl();
    std::string version = ota.GetFirmwareVersion();
    ESP_LOGI(TAG, "new version %s", version.c_str());
    if (notify_) notify_("Cập nhật phần mềm", "Đang tải bản " + version);
    app.Schedule([&app, url, version]() {
        if (app.GetDeviceState() != kDeviceStateIdle) return;   // someone started talking
        app.UpgradeFirmware(url, version);
    });
}
