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
    ptt = s.GetInt("q_ptt", 0) != 0;
    mic_gain_x10 = s.GetInt("q_gain", 375);
    ui_style = s.GetInt("q_ui", 0);
    accent = s.GetInt("q_accent", 0);
    look_to_talk = s.GetInt("q_look", 0) != 0;
}

void QuickState::Save() {
    Settings s("robot", true);
    s.SetInt("q_mic", mic_off ? 1 : 0);
    s.SetInt("q_silent", silent ? 1 : 0);
    s.SetInt("q_dnd", dnd ? 1 : 0);
    s.SetInt("q_cam_off", camera_off ? 1 : 0);
    s.SetInt("q_lock", autolock.load());
    s.SetInt("q_vol", volume_before.load());
    s.SetInt("q_ptt", ptt ? 1 : 0);
    s.SetInt("q_gain", mic_gain_x10.load());
    s.SetInt("q_ui", ui_style.load());
    s.SetInt("q_accent", accent.load());
    s.SetInt("q_look", look_to_talk ? 1 : 0);
}
