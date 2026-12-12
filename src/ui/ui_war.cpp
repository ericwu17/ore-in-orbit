// ui_war.cpp — the War log window: the War Office's briefings and
// after-action reports received so far (see sim/war.h), the latest first.
#include "ui/ui.h"
#include "ui/ui_internal.h"

#include <algorithm>
#include <string>

namespace ui {

WarUiState g_war;
StoryUiState g_story;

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
    // The latest first: once every act is done, the War Office's last word.
    if (act >= war_act_count()) {
        ImGui::SeparatorText("The war effort is complete");
        ImGui::TextUnformatted(war_epilogue());
    }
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

void FollowActs(const Progress& progress) {
    StoryUiState& s = g_story;
    const int act = progress.act();
    if (s.progress != &progress) {
        s = {&progress, act, {}, 0.0};  // a new or loaded game: nothing to tell yet
        return;
    }
    for (; s.seen_act < act; ++s.seen_act) {
        if (s.queue.empty())
            s.shown_at = ImGui::GetTime();
        s.queue.push_back(s.seen_act);
    }
    s.seen_act = act;
}

void DrawStoryScreen() {
    StoryUiState& s = g_story;
    constexpr const char* kPopup = "##story";
    if (s.queue.empty()) {
        if (ImGui::IsPopupOpen(kPopup))
            ImGui::CloseCurrentPopup();
        return;
    }
    if (!ImGui::IsPopupOpen(kPopup)) {
        ImGui::OpenPopup(kPopup);
        PlayUi(audio::Sound::GameDeliveryComplete);
    }
    const int done = s.queue.front();
    const bool won = done + 1 >= war_act_count();
    const WarAct& act = war_acts()[static_cast<std::size_t>(done)];
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->Pos);
    ImGui::SetNextWindowSize(viewport->Size);
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, theme::kBackdrop);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const bool open = ImGui::BeginPopupModal(kPopup, nullptr,
                                             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                                 ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
    if (!open)
        return;

    // Fades in over half a second, stars drifting behind.
    const float alpha = std::clamp(static_cast<float>(ImGui::GetTime() - s.shown_at) / 0.5f, 0.0f, 1.0f);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 vmin = viewport->Pos;
    const ImVec2 vmax(vmin.x + viewport->Size.x, vmin.y + viewport->Size.y);
    theme::DrawStarfield(draw, vmin, vmax, ImVec2(0.0f, 0.0f), alpha, true);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);

    // One column down the middle, centered on the screen as it was last
    // frame (its height isn't known till it's drawn).
    static float column_h = 0.0f;
    const float fh = ImGui::GetFrameHeight();
    const float width = std::min(fh * 30.0f, viewport->Size.x - fh * 4.0f);
    const float x = (viewport->Size.x - width) * 0.5f;
    ImGui::SetCursorPos(ImVec2(x, std::max(fh, (viewport->Size.y - column_h) * 0.5f)));
    ImGui::BeginGroup();
    ImGui::PushTextWrapPos(x + width);
    const auto centered = [&](const char* text, ImVec4 color) {
        const float w = ImGui::CalcTextSize(text).x;
        ImGui::SetCursorPosX(x + std::max(0.0f, (width - w) * 0.5f));
        ImGui::TextColored(color, "%s", text);
    };
    const auto rule = [&](ImVec4 color) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec2 a(viewport->Pos.x + x, p.y + fh * 0.2f);
        theme::DrawHazardStripes(draw, a, ImVec2(a.x + width, a.y + fh * 0.3f), color, alpha);
        ImGui::Dummy(ImVec2(width, fh * 0.9f));
    };
    const std::string header = won ? "THE WAR EFFORT IS COMPLETE"
                                   : "ACT " + std::to_string(done + 1) + " OF " + std::to_string(war_act_count()) +
                                         " COMPLETE";
    theme::PushMono(theme::kFontBody);
    centered(header.c_str(), won ? theme::kGood : theme::kTeal);
    theme::PopMono();
    theme::PushMono(theme::kFontHuge * (won ? 1.6f : 1.2f));
    centered(won ? "VICTORY" : act.name, theme::kText);
    theme::PopMono();
    if (won) {
        theme::PushMono(theme::kFontTitle);
        centered("You have won the game.", theme::kAccent);
        theme::PopMono();
    }
    rule(won ? theme::kGood : theme::kAccent);
    ImGui::SetCursorPosX(x);
    ImGui::TextColored(theme::kTextDim, "%s", won ? (std::string("Act ") + std::to_string(done + 1) + ", " + act.name +
                                                    ": the after-action report").c_str()
                                                 : "After-action report");
    ImGui::SetCursorPosX(x);
    ImGui::TextUnformatted(act.report);
    ImGui::Dummy(ImVec2(0.0f, fh * 0.5f));
    if (won) {
        ImGui::SetCursorPosX(x);
        ImGui::TextColored(theme::kTextDim, "From the War Office");
        ImGui::SetCursorPosX(x);
        ImGui::TextUnformatted(war_epilogue());
    } else {
        const WarAct& next = war_acts()[static_cast<std::size_t>(done + 1)];
        ImGui::SetCursorPosX(x);
        theme::PushMono(theme::kFontTitle);
        ImGui::TextColored(theme::kAccent, "ACT %d: %s", done + 2, next.name);
        theme::PopMono();
        ImGui::SetCursorPosX(x);
        ImGui::TextColored(theme::kTextDim, "New orders from Home");
        ImGui::SetCursorPosX(x);
        ImGui::TextUnformatted(next.briefing);
    }
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(0.0f, fh * 0.8f));
    const ImVec2 button(fh * 9.0f, fh * 1.6f);
    ImGui::SetCursorPosX(x + (width - button.x) * 0.5f);
    const bool keys = alpha >= 1.0f && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
                                        ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) ||
                                        ImGui::IsKeyPressed(ImGuiKey_Space, false) ||
                                        ImGui::IsKeyPressed(ImGuiKey_Escape, false));
    if (theme::PrimaryButton(won ? "Keep playing" : "Continue", button) || keys) {
        s.queue.erase(s.queue.begin());
        s.shown_at = ImGui::GetTime();
        PlayUi(audio::Sound::UiPanelClose);
        if (s.queue.empty())
            ImGui::CloseCurrentPopup();
    }
    if (won) {
        ImGui::SetCursorPosX(x);
        centered("The quotas go on. The War log keeps every dispatch.", theme::kTextDim);
    }
    ImGui::EndGroup();
    column_h = ImGui::GetItemRectSize().y;
    ImGui::PopStyleVar();
    ImGui::EndPopup();
}

}  // namespace ui

bool StoryScreenShowing() {
    return !ui::g_story.queue.empty();
}
