#pragma once

#include <functional>
#include <string>

// "Chế độ lễ tân": visitors can use the apps, but the quick panel, the settings and the
// power menu ask for a PIN first. The PIN comes from the admin's profile ("kiosk_pin")
// or is set on the device (Cài đặt > Chế độ lễ tân). A right PIN unlocks for 2 minutes
// (or until the screen goes off). Everything here runs on the LVGL task.
namespace kiosk {

bool Enabled();         // a PIN is set (admin or local)
bool ForcedByAdmin();   // the admin's profile sets the PIN
bool Locked();          // enabled and not unlocked recently
void Relock();          // screen off: ask again next time

// Runs `then` now when not locked, otherwise after the right PIN (nothing on cancel).
void Guard(std::function<void()> then);
// Asks a new PIN twice and keeps it on the device; done(true) once saved.
void SetupPin(std::function<void(bool)> done);
void ClearLocalPin();
bool PadOpen();

}  // namespace kiosk
