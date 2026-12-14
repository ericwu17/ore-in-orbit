// ui_war.cpp — the story screen: the full-screen cut that opens a new game
// with the first act's briefing, and the one when an act is done, with
// its after-action report and the next act's briefing (see sim/war.h). It
// is the only place the story is told.
#include "ui/ui.h"
#include "ui/ui_internal.h"

#include <algorithm>
#include <string>

namespace ui {

StoryUiState g_story;

void FollowActs(const Progress& progress) {
    StoryUiState& s = g_story;
    const int act = progress.act();
    if (s.progress != &progress) {
        // A new or loaded game: nothing to tell yet, but a new game's orders.
        const bool opening = s.opening;
        s = {&progress, act, {}, ImGui::GetTime(), false};
        if (opening && act == 0)
            s.queue.push_back(kOpeningStory);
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
    const int done = s.queue.front();
    const bool opening = done == kOpeningStory;
    if (!ImGui::IsPopupOpen(kPopup)) {
        ImGui::OpenPopup(kPopup);
        PlayUi(opening ? audio::Sound::UiPanelOpen : audio::Sound::GameDeliveryComplete);
    }
    const bool won = !opening && done + 1 >= war_act_count();
    const WarAct& act = war_acts()[static_cast<std::size_t>(opening ? 0 : done)];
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
    const std::string header = opening ? "ACT 1 OF " + std::to_string(war_act_count())
                               : won   ? "PLACEHOLDER HEADING"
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
    if (opening) {
        ImGui::SetCursorPosX(x);
        ImGui::TextColored(theme::kTextDim,
                           "This is a placeholder that explains the plot behind the game. It is meant to be very "
                           "exciting and give lore about why you need to deliver items through providers.");
        ImGui::Dummy(ImVec2(0.0f, fh * 0.5f));
        ImGui::SetCursorPosX(x);
        ImGui::TextColored(theme::kTextDim, "Placeholder label");
        ImGui::SetCursorPosX(x);
        ImGui::TextUnformatted(act.briefing);
    } else {
        ImGui::SetCursorPosX(x);
        ImGui::TextColored(theme::kTextDim, "%s",
                           won ? (std::string("Act ") + std::to_string(done + 1) + ", " + act.name +
                                  ": placeholder label")
                                     .c_str()
                               : "Placeholder label");
        ImGui::SetCursorPosX(x);
        ImGui::TextUnformatted(act.report);
        ImGui::Dummy(ImVec2(0.0f, fh * 0.5f));
    }
    if (won) {
        ImGui::SetCursorPosX(x);
        ImGui::TextColored(theme::kTextDim, "Placeholder label");
        ImGui::SetCursorPosX(x);
        ImGui::TextUnformatted(war_epilogue());
    } else if (!opening) {
        const WarAct& next = war_acts()[static_cast<std::size_t>(done + 1)];
        ImGui::SetCursorPosX(x);
        theme::PushMono(theme::kFontTitle);
        ImGui::TextColored(theme::kAccent, "ACT %d: %s", done + 2, next.name);
        theme::PopMono();
        ImGui::SetCursorPosX(x);
        ImGui::TextColored(theme::kTextDim, "Placeholder label");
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
    if (theme::PrimaryButton(opening ? "Begin" : won ? "Keep playing" : "Continue", button) || keys) {
        s.queue.erase(s.queue.begin());
        s.shown_at = ImGui::GetTime();
        PlayUi(audio::Sound::UiPanelClose);
        if (s.queue.empty())
            ImGui::CloseCurrentPopup();
    }
    if (won) {
        ImGui::SetCursorPosX(x);
        centered("Placeholder closing line.", theme::kTextDim);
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

void ShowOpeningBriefing() {
    ui::g_story.opening = true;
}
