// ui_war.cpp — the story screen: the full-screen cut that opens a new game
// with the first act's briefing, and the one when an act is done, with
// its after-action report and the next act's briefing (see sim/war.h). It
// is the only place the story is told. The tutorial's intro and outro
// (sim/tutorial.h) are pages of it too.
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
        // A new or loaded game: nothing to tell yet, but a new game's orders
        // (after, in a new tutorial, its intro).
        const bool opening = s.opening;
        const bool intro = s.tutorial_intro;
        s = {&progress, act, {}, ImGui::GetTime(), false, false};
        if (intro)
            s.queue.push_back(kTutorialIntro);
        if (opening && act == 0)
            s.queue.push_back(kOpeningStory);
        return;
    }
    for (; s.seen_act < act; ++s.seen_act)
        QueueStoryScreen(s.seen_act);
    s.seen_act = act;
}

void QueueStoryScreen(int screen) {
    StoryUiState& s = g_story;
    if (s.queue.empty())
        s.shown_at = ImGui::GetTime();
    s.queue.push_back(screen);
}

namespace {

// A story page's column, `width` across at `x` (in the window) and fading
// in with `alpha`: what draws its lines.
struct StoryColumn {
    ImDrawList* draw;
    float x;
    float width;
    float alpha;

    // `text` centered, in `color`.
    void Centered(const char* text, ImVec4 color) const {
        const float w = ImGui::CalcTextSize(text).x;
        ImGui::SetCursorPosX(x + std::max(0.0f, (width - w) * 0.5f));
        ImGui::TextColored(color, "%s", text);
    }
    // A hazard-striped rule across it.
    void Rule(ImVec4 color) const {
        const float fh = ImGui::GetFrameHeight();
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec2 a(ImGui::GetWindowPos().x + x, p.y + fh * 0.2f);
        theme::DrawHazardStripes(draw, a, ImVec2(a.x + width, a.y + fh * 0.3f), color, alpha);
        ImGui::Dummy(ImVec2(width, fh * 0.9f));
    }
    // A paragraph: a dim label over it (none if empty), then `text`.
    void Paragraph(const char* label, const char* text, bool space_after) const {
        if (*label) {
            ImGui::SetCursorPosX(x);
            ImGui::TextColored(theme::kTextDim, "%s", label);
        }
        ImGui::SetCursorPosX(x);
        ImGui::TextUnformatted(text);
        if (space_after)
            ImGui::Dummy(ImVec2(0.0f, ImGui::GetFrameHeight() * 0.5f));
    }
    // The page's heading: `header` (small, in `header_color`) over `title`
    // (huge, `scale` times), then a rule in `rule_color`. With `subtitle`,
    // it goes between the title and the rule, in amber.
    void Heading(const char* header, ImVec4 header_color, const char* title, float scale, const char* subtitle,
                 ImVec4 rule_color) const {
        theme::PushMono(theme::kFontBody);
        Centered(header, header_color);
        theme::PopMono();
        theme::PushMono(theme::kFontHuge * scale);
        Centered(title, theme::kText);
        theme::PopMono();
        if (*subtitle) {
            theme::PushMono(theme::kFontTitle);
            Centered(subtitle, theme::kAccent);
            theme::PopMono();
        }
        Rule(rule_color);
    }
};

// What a story page's buttons asked for.
enum class StoryChoice {
    None,
    Next,      // the main button (or Enter, Space or Escape)
    MainMenu,  // the second one, on the tutorial's outro
};

// An act just done, or (`opening`) the first act's briefing.
void DrawActPage(const StoryColumn& c, int done, bool opening) {
    const bool won = !opening && done + 1 >= war_act_count();
    const WarAct& act = war_acts()[static_cast<std::size_t>(opening ? 0 : done)];
    const std::string header = opening ? "ACT 1 OF " + std::to_string(war_act_count())
                               : won   ? "PLACEHOLDER HEADING"
                                       : "ACT " + std::to_string(done + 1) + " OF " + std::to_string(war_act_count()) +
                                           " COMPLETE";
    c.Heading(header.c_str(), won ? theme::kGood : theme::kTeal, won ? "VICTORY" : act.name, won ? 1.6f : 1.2f,
              won ? "You have won the game." : "", won ? theme::kGood : theme::kAccent);
    if (opening) {
        c.Paragraph("",
                    "This is a placeholder that explains the plot behind the game. It is meant to be very "
                    "exciting and give lore about why you need to deliver items through providers.",
                    true);
        c.Paragraph("Placeholder label", act.briefing, false);
    } else {
        const std::string label =
            won ? std::string("Act ") + std::to_string(done + 1) + ", " + act.name + ": placeholder label"
                : std::string("Placeholder label");
        c.Paragraph(label.c_str(), act.report, true);
    }
    if (won) {
        c.Paragraph("Placeholder label", war_epilogue(), false);
    } else if (!opening) {
        const WarAct& next = war_acts()[static_cast<std::size_t>(done + 1)];
        ImGui::SetCursorPosX(c.x);
        theme::PushMono(theme::kFontTitle);
        ImGui::TextColored(theme::kAccent, "ACT %d: %s", done + 2, next.name);
        theme::PopMono();
        c.Paragraph("Placeholder label", next.briefing, false);
    }
}

// The tutorial's intro, or its outro: what comes after it.
void DrawTutorialPage(const StoryColumn& c, bool intro) {
    c.Heading(intro ? "TUTORIAL" : "TUTORIAL COMPLETE", intro ? theme::kTeal : theme::kGood, "Basic training", 1.2f,
              "", intro ? theme::kAccent : theme::kGood);
    c.Paragraph("", intro ? kTutorialIntroText : kTutorialOutroText, true);
    if (intro)
        return;
    ImGui::SetCursorPosX(c.x);
    theme::PushMono(theme::kFontTitle);
    ImGui::TextColored(theme::kAccent, "WHAT COMES NEXT");
    theme::PopMono();
    const std::string acts = "The war's " + std::to_string(war_act_count()) +
                             " acts, each with its orders, and the techs they need";
    const std::string last = "Finishing act " + std::to_string(war_act_count()) + " wins the game";
    const char* next[] = {
        acts.c_str(),
        "Tractor arrays, and the iridium they pull in",
        "Processors, and the Starforge",
        "Levelled research",
        last.c_str(),
    };
    for (const char* line : next) {
        ImGui::SetCursorPosX(c.x);
        ImGui::Bullet();
        ImGui::SameLine();
        ImGui::TextUnformatted(line);
    }
    ImGui::Dummy(ImVec2(0.0f, ImGui::GetFrameHeight() * 0.5f));
    const std::string keys = std::string("Look anything up in the encyclopedia (") + KeyName(Action::Encyclopedia) +
                             "), and see every key with " + KeyName(Action::KeysList) + ".";
    ImGui::SetCursorPosX(c.x);
    ImGui::TextColored(theme::kTextDim, "%s", keys.c_str());
}

}  // namespace

bool DrawStoryScreen() {
    StoryUiState& s = g_story;
    constexpr const char* kPopup = "##story";
    if (s.queue.empty()) {
        if (ImGui::IsPopupOpen(kPopup))
            ImGui::CloseCurrentPopup();
        return false;
    }
    const int done = s.queue.front();
    const bool opening = done == kOpeningStory;
    const bool intro = done == kTutorialIntro;
    const bool outro = done == kTutorialOutro;
    const bool tutorial = intro || outro;
    if (!ImGui::IsPopupOpen(kPopup)) {
        ImGui::OpenPopup(kPopup);
        PlayUi(opening || intro ? audio::Sound::UiPanelOpen : audio::Sound::GameDeliveryComplete);
    }
    const bool won = !opening && !tutorial && done + 1 >= war_act_count();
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
        return false;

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
    const StoryColumn column{draw, x, width, alpha};
    if (tutorial)
        DrawTutorialPage(column, intro);
    else
        DrawActPage(column, done, opening);
    ImGui::PopTextWrapPos();

    // The buttons: the main one, and on the outro, Main menu beside it.
    ImGui::Dummy(ImVec2(0.0f, fh * 0.8f));
    const ImVec2 button(fh * 9.0f, fh * 1.6f);
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float row_w = outro ? button.x * 2.0f + spacing : button.x;
    ImGui::SetCursorPosX(x + (width - row_w) * 0.5f);
    const bool keys = alpha >= 1.0f && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
                                        ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) ||
                                        ImGui::IsKeyPressed(ImGuiKey_Space, false) ||
                                        ImGui::IsKeyPressed(ImGuiKey_Escape, false));
    const char* label = opening || intro ? "Begin" : won || outro ? "Keep playing" : "Continue";
    StoryChoice choice = StoryChoice::None;
    if (theme::PrimaryButton(label, button) || keys)
        choice = StoryChoice::Next;
    if (outro) {
        ImGui::SameLine();
        if (theme::Button("Main menu", button))
            choice = StoryChoice::MainMenu;
    }
    if (choice != StoryChoice::None) {
        s.queue.erase(s.queue.begin());
        s.shown_at = ImGui::GetTime();
        PlayUi(audio::Sound::UiPanelClose);
        if (s.queue.empty())
            ImGui::CloseCurrentPopup();
    }
    if (won)
        column.Centered("Placeholder closing line.", theme::kTextDim);
    ImGui::EndGroup();
    column_h = ImGui::GetItemRectSize().y;
    ImGui::PopStyleVar();
    ImGui::EndPopup();
    return choice == StoryChoice::MainMenu;
}

}  // namespace ui

bool StoryScreenShowing() {
    return !ui::g_story.queue.empty();
}

void ShowOpeningBriefing() {
    ui::g_story.opening = true;
}

void ShowTutorialIntro() {
    ui::g_story.tutorial_intro = true;
}
