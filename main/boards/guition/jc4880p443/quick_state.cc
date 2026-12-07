#include "quick_state.h"

#include "settings.h"

QuickState& QuickState::Get() {
    static QuickState state;
    return state;
}

int QuickState::AutolockMinutes(int index) {
    static const int kMinutes[kAutolockSteps] = {0, 1, 5, 15};
    return index >= 0 && index < kAutolockSteps ? kMinutes[index] : 0;
}

void QuickState::Load() {
    Settings s("robot", false);
    mic_off = s.GetInt("q_mic", 0) != 0;
    silent = s.GetInt("q_silent", 0) != 0;
    dnd = s.GetInt("q_dnd", 0) != 0;
    camera_off = s.GetInt("q_cam_off", 0) != 0;
    autolock = s.GetInt("q_lock", 0);
    volume_before = s.GetInt("q_vol", 70);
}

void QuickState::Save() {
    Settings s("robot", true);
    s.SetInt("q_mic", mic_off ? 1 : 0);
    s.SetInt("q_silent", silent ? 1 : 0);
    s.SetInt("q_dnd", dnd ? 1 : 0);
    s.SetInt("q_cam_off", camera_off ? 1 : 0);
    s.SetInt("q_lock", autolock.load());
    s.SetInt("q_vol", volume_before.load());
}
