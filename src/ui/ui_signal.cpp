// ui_signal.cpp — the Signal log window: the entries the deliveries have
// decoded so far (see sim/story.h), thread by thread, with what the next
// one in each waits on.
#include "ui/ui_internal.h"

#include "sim/story.h"

#include <cstring>
#include <string>

namespace ui {

SignalUiState g_signal;

namespace {

// The threads, as the log heads them: the chain whose deliveries tell
// each, and what it's about.
struct Thread {
    const char* role;     // its chain's role, or null for the Lantern
    const char* heading;
};
constexpr Thread kThreads[] = {
    {"Observatory", "The bearing (Observatory)"},
    {"Electronics works", "The message (Electronics works)"},
    {"Frontier outpost", "The scavengers (Frontier outpost)"},
    {nullptr, "The Lantern"},
};

const char* Ordinal(int n) {
    static constexpr const char* kOrdinals[] = {"1st", "2nd", "3rd", "4th", "5th", "6th"};
    return n >= 0 && n < 6 ? kOrdinals[n] : "next";
}

}  // namespace

void ToggleSignalLog() {
    g_signal.shown = !g_signal.shown;
    PlayUi(g_signal.shown ? audio::Sound::UiPanelOpen : audio::Sound::UiPanelClose);
}

void DrawSignalWindow(const World& world) {
    SignalUiState& s = g_signal;
    if (!s.shown)
        return;
    const float fh = ImGui::GetFrameHeight();
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2(fh * 26.0f, fh * 24.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(fh * 18.0f, fh * 10.0f),
                                        ImVec2(viewport->WorkSize.x * 0.95f, viewport->WorkSize.y * 0.9f));
    bool open = true;
    const bool visible = ImGui::Begin("Signal log", &open, ImGuiWindowFlags_NoCollapse);
    if (!open) {
        s.shown = false;
        PlayUi(audio::Sound::UiPanelClose);
    }
    if (!visible || !open) {
        ImGui::End();
        return;
    }
    const Progress& progress = world.get_fleet().get_progress();
    const StarMap& map = world.get_map();
    const bool reached = lantern_reached(map);
    const std::vector<SignalEntry>& entries = signal_entries();
    const std::size_t decoded = signal_log(progress, reached).size();

    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(theme::kTextDim,
                       "A pulse from beyond the charted sectors. Each delivery to the Observatory, the "
                       "Electronics works and the Frontier outpost decodes more of it. %zu of %zu entries "
                       "decoded.",
                       decoded, entries.size());
    for (const Thread& thread : kThreads) {
        ImGui::SeparatorText(thread.heading);
        bool waiting_shown = false;  // only the next entry in a thread says what it waits on
        for (std::size_t e = 0; e < entries.size(); ++e) {
            const SignalEntry& entry = entries[e];
            const bool in_thread = thread.role ? entry.trigger == SignalTrigger::Delivery &&
                                                     std::strcmp(entry.role, thread.role) == 0
                                               : entry.trigger == SignalTrigger::Lantern;
            if (!in_thread)
                continue;
            if (signal_unlocked(e, progress, reached)) {
                ImGui::PushFont(nullptr, theme::kFontTitle);
                ImGui::TextColored(theme::kTeal, "%s", entry.title);
                ImGui::PopFont();
                ImGui::TextUnformatted(entry.text);
                ImGui::Spacing();
            } else if (!waiting_shown) {
                waiting_shown = true;
                if (entry.trigger == SignalTrigger::Lantern) {
                    const int lantern = lantern_sector(map);
                    if (lantern_charted(progress) && lantern >= 0)
                        ImGui::TextColored(theme::kTextDim, "Not yet decoded: reach the Lantern, in %s, and beat "
                                                            "whatever guards it.",
                                           map.at(lantern).name.c_str());
                    else
                        ImGui::TextColored(theme::kTextDim, "Not yet decoded: find where the signal comes from.");
                } else {
                    const int chain = chain_of_role(entry.role);
                    const int sector = chain >= 0 ? map.chain_sector(chain) : -1;
                    const std::string where = sector >= 0 ? ", in " + map.at(sector).name : std::string();
                    ImGui::TextColored(theme::kTextDim, "Not yet decoded: make the %s delivery to the %s%s.",
                                       Ordinal(entry.step), entry.role, where.c_str());
                }
            }
        }
    }
    ImGui::PopTextWrapPos();
    ImGui::End();
}

}  // namespace ui
