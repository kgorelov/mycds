#include "gui/app/input_shortcuts.h"

#include <algorithm>

namespace mycds::gui {

void HandlePlayerShortcuts(GuiSessionState& session, ImGuiIO& io, bool& running) {
    auto& model = session.model;

    if (ImGui::IsKeyPressed(ImGuiKey_F10) ||
        (io.KeyCtrl && !io.KeyAlt && !io.KeySuper && ImGui::IsKeyPressed(ImGuiKey_Q))) {
        running = false;
    }

    if (model.is_eject_menu_open()) {
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            model.close_eject_menu();
        }
        return;
    }

    if (io.WantTextInput) {
        return;
    }

    io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;

    struct SimpleBinding {
        ImGuiKey key;
        void (*action)(CdDisplayModel&);
    };
    constexpr SimpleBinding kBindings[] = {
        {ImGuiKey_Space,    [](CdDisplayModel& m) { m.toggle_play_pause(); }},
        {ImGuiKey_X,        [](CdDisplayModel& m) { m.stop(); }},
        {ImGuiKey_E,        [](CdDisplayModel& m) { m.open_eject_menu(); }},
        {ImGuiKey_Escape,   [](CdDisplayModel& m) { m.stop(); m.open_eject_menu(); }},
        {ImGuiKey_S,        [](CdDisplayModel& m) { m.toggle_shuffle(); }},
        {ImGuiKey_R,        [](CdDisplayModel& m) { m.toggle_repeat(); }},
        {ImGuiKey_N,        [](CdDisplayModel& m) { m.next_track(); }},
        {ImGuiKey_PageDown, [](CdDisplayModel& m) { m.next_track(); }},
        {ImGuiKey_DownArrow,[](CdDisplayModel& m) { m.next_track(); }},
        {ImGuiKey_P,        [](CdDisplayModel& m) { m.prev_track(); }},
        {ImGuiKey_PageUp,   [](CdDisplayModel& m) { m.prev_track(); }},
        {ImGuiKey_UpArrow,  [](CdDisplayModel& m) { m.prev_track(); }},
        {ImGuiKey_C,        [](CdDisplayModel& m) { m.toggle_connectivity(); }},
    };

    for (const auto& binding : kBindings) {
        if (ImGui::IsKeyPressed(binding.key)) {
            if ((binding.key == ImGuiKey_X || binding.key == ImGuiKey_Escape) &&
                session.is_record_import_active()) {
                session.cancel_record_import();
            }
            binding.action(model);
        }
    }

    const double seek_dt = std::min(static_cast<double>(io.DeltaTime), 0.05);
    const bool fast_rew = ImGui::IsKeyDown(ImGuiKey_LeftBracket) ||
                          (io.KeyShift && ImGui::IsKeyDown(ImGuiKey_LeftArrow));
    const bool fast_ff = ImGui::IsKeyDown(ImGuiKey_RightBracket) ||
                         (io.KeyShift && ImGui::IsKeyDown(ImGuiKey_RightArrow));
    if (fast_rew) {
        model.seek_backward(60.0 * seek_dt);
    } else if (ImGui::IsKeyDown(ImGuiKey_LeftArrow)) {
        model.seek_backward(20.0 * seek_dt);
    }
    if (fast_ff) {
        model.seek_forward(60.0 * seek_dt);
    } else if (ImGui::IsKeyDown(ImGuiKey_RightArrow)) {
        model.seek_forward(20.0 * seek_dt);
    }

    const bool vol_up = ImGui::IsKeyDown(ImGuiKey_Equal) || ImGui::IsKeyDown(ImGuiKey_KeypadAdd);
    const bool vol_down = ImGui::IsKeyDown(ImGuiKey_Minus) || ImGui::IsKeyDown(ImGuiKey_KeypadSubtract);
    if (vol_up != vol_down) {
        const bool initial_press =
            (vol_up && (ImGui::IsKeyPressed(ImGuiKey_Equal, false) ||
                        ImGui::IsKeyPressed(ImGuiKey_KeypadAdd, false))) ||
            (vol_down && (ImGui::IsKeyPressed(ImGuiKey_Minus, false) ||
                          ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract, false)));
        session.volume_key_hold_seconds += seek_dt;
        const double accel = std::min(1.0, session.volume_key_hold_seconds / 0.9);
        const double rate = 0.15 + 1.35 * accel * accel;
        const double step = initial_press ? std::max(0.01, rate * seek_dt) : (rate * seek_dt);
        const double dir = vol_up ? 1.0 : -1.0;
        model.set_volume(model.volume() + dir * step);
    } else {
        session.volume_key_hold_seconds = 0.0;
    }

    // Direct track selection (1-9 for tracks 1-9, 0 for track 10)
    for (int i = 0; i < 10; ++i) {
        const ImGuiKey digit_key = static_cast<ImGuiKey>(ImGuiKey_0 + i);
        const ImGuiKey keypad_key = static_cast<ImGuiKey>(ImGuiKey_Keypad0 + i);
        if (ImGui::IsKeyPressed(digit_key) || ImGui::IsKeyPressed(keypad_key)) {
            model.jump_to_track(i == 0 ? 10 : i);
        }
    }
}

} // namespace mycds::gui
