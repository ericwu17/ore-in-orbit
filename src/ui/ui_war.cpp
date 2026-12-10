// ui_war.cpp — the War log window: the War Office's briefings and
// after-action reports received so far (see sim/war.h), the latest first.
#include "ui/ui_internal.h"

#include <string>

namespace ui {

WarUiState g_war;

namespace {

// Keeps g_war following `progress`: a new or loaded game resets what's
// been read (nothing, in a game not yet begun, so its first briefing shows
// as new; everything so far, otherwise).
void Follow(const Progress& progress) {
    if (g_war.progress == &progress)
        return;
    g_war.progress = &progress;
    g_war.read = progress.done_count() == 0 ? 0 : war_log(progress).size();
}

}  // namespace

void ToggleWarLog() {
    g_war.shown = !g_war.shown;
    g_war.read_when_opened = g_war.read;
    PlayUi(g_war.shown ? audio::Sound::UiPanelOpen : audio::Sound::UiPanelClose);
}

std::size_t WarLogUnread(const Progress& progress) {
    Follow(progress);
    const std::size_t received = war_log(progress).size();
    return received > g_war.read ? received - g_war.read : 0;
}

void DrawWarLogWindow(const World& world) {
    WarUiState& s = g_war;
    if (!s.shown)
        return;
    const Progress& progress = world.get_fleet().get_progress();
    Follow(progress);
    const float fh = ImGui::GetFrameHeight();
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2(fh * 26.0f, fh * 24.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(fh * 18.0f, fh * 10.0f),
                                        ImVec2(viewport->WorkSize.x * 0.95f, viewport->WorkSize.y * 0.9f));
    bool open = true;
    const bool visible = ImGui::Begin("War log", &open, ImGuiWindowFlags_NoCollapse);
    if (!open) {
        s.shown = false;
        PlayUi(audio::Sound::UiPanelClose);
    }
    if (!visible || !open) {
        ImGui::End();
        return;
    }
    const std::vector<Dispatch> log = war_log(progress);
    s.read = log.size();  // open: everything in it is read

    ImGui::PushTextWrapPos(0.0f);
    const int act = progress.act();
    ImGui::TextColored(theme::kTextDim,
                       "Home is at war, far beyond the charted sectors. Every delivery is taken at Home, and every crate goes "
                       "to the front.");
    if (act < war_act_count())
        ImGui::TextColored(theme::kAccent, "Act %d of %d: %s", act + 1, war_act_count(),
                           war_acts()[static_cast<std::size_t>(act)].name);
    else
        ImGui::TextColored(theme::kGood, "Every act is done. The war goes on through the quotas.");
    // The latest first.
    for (std::size_t i = log.size(); i-- > 0;) {
        const Dispatch& d = log[i];
        const std::string heading = "Act " + std::to_string(d.act + 1) + ": " + d.title() +
                                    (d.report ? " (after-action report)" : " (briefing)");
        ImGui::SeparatorText(heading.c_str());
        if (i >= s.read_when_opened)
            ImGui::TextColored(theme::kWarnText, "New");
        ImGui::TextUnformatted(d.text());
        if (!d.report) {
            // What the act asked for.
            std::string asks;
            for (const Requisition& r : war_acts()[static_cast<std::size_t>(d.act)].requisitions)
                asks += (asks.empty() ? "" : ", ") + std::string(r.name);
            ImGui::TextColored(theme::kTextDim, "Requisitions: %s", asks.c_str());
        }
    }
    ImGui::PopTextWrapPos();
    ImGui::End();
}

}  // namespace ui
