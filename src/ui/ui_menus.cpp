// ui_menus.cpp — the screens outside a game: the main menu (and its
// tutorial page), the save list, the settings and the credits (see ui.h).
#include "ui/ui.h"
#include "ui/ui_internal.h"

#include "persistence/save_file.h"
#include "persistence/save_slots.h"
#include "persistence/settings_file.h"
#include "sim/tutorial.h"
#include "sim/world.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <ctime>

namespace ui {

namespace fs = std::filesystem;

namespace {

// The save list screen's state. Reset, and the list read from disk, each
// time the screen opens; read again after each change it makes.
struct SaveListUiState {
    std::vector<SaveSlot> slots;
    int drawn_frame = -1;  // ImGui::GetFrameCount() when last drawn
    // The save whose name is being edited, and the edit.
    std::optional<fs::path> renaming;
    char new_name[64] = {};
    bool focus_name = false;
    // The save waiting for the player to confirm deleting it.
    std::optional<fs::path> deleting;
    std::string deleting_name;
    // New game pressed: the page naming the new world shows instead of the
    // list, until it starts the game or goes back.
    bool naming_new_game = false;
    char new_game_name[64] = {};
    bool focus_new_game_name = false;
};
SaveListUiState g_saves;

constexpr const char* kDeletePopup = "Delete save?";

// "2026-10-19 14:05", in local time.
std::string FormatSavedAt(std::int64_t saved_at) {
    const auto t = static_cast<std::time_t>(saved_at);
    const std::tm* local = std::localtime(&t);
    char text[32] = "?";
    if (local)
        std::strftime(text, sizeof text, "%Y-%m-%d %H:%M", local);
    return text;
}

// "1:02:03": hours, minutes and seconds of play.
std::string FormatPlayed(Tick ticks) {
    const Tick seconds = ticks / kTicksPerSecond;
    char text[32];
    std::snprintf(text, sizeof text, "%llu:%02llu:%02llu", static_cast<unsigned long long>(seconds / 3600),
                  static_cast<unsigned long long>(seconds / 60 % 60), static_cast<unsigned long long>(seconds % 60));
    return text;
}

// A row of the credits page.
struct Credit {
    const char* name;
    const char* used_for;
    const char* author;
    const char* license;
};

constexpr Credit kCredits[] = {
    {"SDL3", "Window, input and sound", "Sam Lantinga", "zlib"},
    {"Dear ImGui", "The interface", "Omar Cornut", "MIT"},
    {"ImPlot", "Plots", "Evan Pezent", "MIT"},
    {"nlohmann::json", "Saves and blueprints", "Niels Lohmann", "MIT"},
    {"stb_image", "Loading images", "Sean Barrett", "MIT or public domain"},
    {"Chakra Petch", "Interface text", "Cadson Demak", "SIL OFL 1.1"},
    {"Silkscreen", "Headings and numbers", "Jason Kottke", "SIL OFL 1.1"},
};

// The page New game opens: a name for the new world (starting as
// next_default_name()), Start (or Enter) to begin, Back (or Escape) to
// return to the list. `message` is why starting failed, if it did.
SaveSelectResult DrawNewGamePage(SaveListUiState& ui, std::string& message) {
    SaveSelectResult result;
    bool back = false;

    BeginFullscreenPage("##new_game");
    DrawPageStarfield();
    const float fh = ImGui::GetFrameHeight();
    const float width = std::min(ImGui::GetContentRegionAvail().x, fh * 24.0f);
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - width) * 0.5f);
    ImGui::BeginChild("##new_game_page", ImVec2(width, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);

    theme::SectionHeading("New game");
    ImGui::TextColored(theme::kTextDim, "Name your world:");
    if (ui.focus_new_game_name) {
        ImGui::SetKeyboardFocusHere();
        ui.focus_new_game_name = false;
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    const bool entered = ImGui::InputText("##world_name", ui.new_game_name, sizeof ui.new_game_name,
                                          ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
    // Escape in the field goes straight back, rather than only leaving it.
    if (ImGui::IsItemDeactivated() && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        back = true;
    const std::string name = Trimmed(ui.new_game_name);
    if (name.empty())
        ImGui::TextColored(theme::kTextDim, "A world needs a name.");
    if (!message.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(theme::kBad, "%s", message.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::Spacing();

    ImGui::BeginDisabled(name.empty());
    if ((theme::PrimaryButton("Start") || entered) && !name.empty())
        result = {SaveSelectResult::Action::NewGame, {}, name};
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (theme::Button("Back") || ShortcutPressed(ImGuiKey_Escape))
        back = true;

    if (back) {
        ui.naming_new_game = false;
        message.clear();
        result = {};
    }

    ImGui::EndChild();
    ImGui::End();
    return result;
}

}  // namespace

}  // namespace ui

// ui.h's screens are global; the helpers they use are in namespace ui.
using namespace ui;

namespace {

// The main menu's state: whether the tutorial's page is up (Continue or
// Start over), what it says of the tutorial in progress, and whether it is
// asking before starting over. Reset each time the menu opens.
struct MainMenuUiState {
    int drawn_frame = -1;  // ImGui::GetFrameCount() when last drawn
    bool tutorial_page = false;
    std::string progress;  // "Step 7 of 16", "Finished"; empty if it couldn't be read
    bool confirm_start_over = false;
};
MainMenuUiState g_main_menu;

// The tutorial in progress, saved in `path`: how far it got, or why it
// can't be read (in `error`).
std::string TutorialProgress(const fs::path& path, std::string& error) {
    const std::optional<LoadedSave> loaded = load_save_file(path, error);
    if (!loaded)
        return {};
    const Tutorial* tutorial = loaded->world.get_tutorial();
    if (!tutorial) {
        error = "it holds no tutorial";
        return {};
    }
    if (tutorial->finished())
        return "Finished: the world goes on as an ordinary game";
    return "Step " + std::to_string(tutorial->step_index() + 1) + " of " + std::to_string(tutorial_step_count()) +
           ": " + tutorial->current_step()->title;
}

// The page the Tutorial button opens with a tutorial in progress: Continue
// it, or Start over (asking first); Back (or Escape) returns to the menu.
SaveSelectResult DrawTutorialPage(MainMenuUiState& ui, std::string& message) {
    SaveSelectResult result;
    BeginFullscreenPage("##tutorial_page");
    DrawPageStarfield();
    const float fh = ImGui::GetFrameHeight();
    const float width = std::min(ImGui::GetContentRegionAvail().x, fh * 24.0f);
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - width) * 0.5f);
    ImGui::BeginChild("##tutorial_page_body", ImVec2(width, 0.0f), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoBackground);
    theme::SectionHeading("Tutorial");
    ImGui::PushTextWrapPos(0.0f);
    if (!ui.progress.empty()) {
        ImGui::TextColored(theme::kTextDim, "%s",
                           ui.progress.starts_with("Finished") ? "Your tutorial game is saved."
                                                               : "A tutorial is in progress.");
        ImGui::TextUnformatted(ui.progress.c_str());
    }
    if (!message.empty())
        ImGui::TextColored(theme::kBad, "%s", message.c_str());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();

    bool back = false;
    if (ui.confirm_start_over) {
        ImGui::TextColored(theme::kWarnText, "Start over? The tutorial in progress is lost.");
        if (theme::DangerButton("Start over"))
            result.action = SaveSelectResult::Action::StartTutorial;
        ImGui::SameLine();
        if (theme::Button("Cancel") || ShortcutPressed(ImGuiKey_Escape))
            ui.confirm_start_over = false;
    } else {
        if (!ui.progress.empty()) {
            if (theme::PrimaryButton("Continue"))
                result.action = SaveSelectResult::Action::ContinueTutorial;
            ImGui::SameLine();
        }
        if (theme::Button("Start over"))
            ui.confirm_start_over = true;
        ImGui::SameLine();
        if (theme::Button("Back") || ShortcutPressed(ImGuiKey_Escape))
            back = true;
    }
    if (back) {
        ui.tutorial_page = false;
        message.clear();
    }
    ImGui::EndChild();
    ImGui::End();
    return result;
}

}  // namespace

SaveSelectResult DrawMainMenu(Screen& screen, const fs::path& tutorial_path, std::string& message) {
    MainMenuUiState& ui = g_main_menu;
    if (ImGui::GetFrameCount() != ui.drawn_frame + 1) {
        ui = {};
        message.clear();
    }
    ui.drawn_frame = ImGui::GetFrameCount();
    if (ui.tutorial_page)
        return DrawTutorialPage(ui, message);

    SaveSelectResult result;
    BeginFullscreenPage("##main_menu");
    DrawPageStarfield();

    const float fh = ImGui::GetFrameHeight();  // follows font size / DPI scaling
    const ImVec2 button_size = {fh * 8.0f, fh * 1.6f};
    const float spacing = ImGui::GetStyle().ItemSpacing.y;

    // Title plus four buttons, as one block centered vertically.
    theme::PushMono(theme::kFontHuge * 1.4f);
    const float title_h = ImGui::GetTextLineHeight();
    const float title_w = ImGui::CalcTextSize("ORE IN ORBIT").x;
    theme::PopMono();
    const float block_h = title_h + fh * 1.5f + 4.0f * button_size.y + 3.0f * spacing;
    ImGui::SetCursorPosY((ImGui::GetWindowHeight() - block_h) * 0.5f);

    theme::PushMono(theme::kFontHuge * 1.4f);
    CenteredText("ORE IN ORBIT", theme::kText);
    theme::PopMono();
    // A hazard-striped rule under the title.
    const ImVec2 title_max = ImGui::GetItemRectMax();
    const float rule_w = std::max(title_w, button_size.x);
    const ImVec2 rule_min((ImGui::GetWindowWidth() - rule_w) * 0.5f + ImGui::GetWindowPos().x, title_max.y + fh * 0.3f);
    theme::DrawHazardStripes(ImGui::GetWindowDrawList(), rule_min,
                             ImVec2(rule_min.x + rule_w, rule_min.y + fh * 0.35f), theme::kAccent);
    ImGui::Dummy({0.0f, fh * 1.5f - spacing});

    const float button_x = (ImGui::GetWindowWidth() - button_size.x) * 0.5f;
    ImGui::SetCursorPosX(button_x);
    if (theme::PrimaryButton("Play", button_size))
        screen = Screen::SaveSelect;
    ImGui::SetCursorPosX(button_x);
    if (theme::Button("Tutorial", button_size)) {
        // None in progress: start one. Else ask what to do with it.
        message.clear();
        if (!fs::exists(tutorial_path)) {
            result.action = SaveSelectResult::Action::StartTutorial;
        } else {
            std::string error;
            ui.progress = TutorialProgress(tutorial_path, error);
            ui.tutorial_page = true;
            if (ui.progress.empty())
                message = "The tutorial in progress can't be loaded (" + error + "): it can only start over.";
        }
    }
    ImGui::SetItemTooltip("Learn to play, step by step, in a game of its own");
    ImGui::SetCursorPosX(button_x);
    if (theme::Button("Settings", button_size))
        screen = Screen::Settings;
    ImGui::SetCursorPosX(button_x);
    if (theme::Button("Credits", button_size))
        screen = Screen::Credits;
    if (!message.empty()) {
        const float wrap = std::min(ImGui::GetWindowWidth() - fh * 2.0f, fh * 24.0f);
        ImGui::SetCursorPosX((ImGui::GetWindowWidth() - wrap) * 0.5f);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrap);
        ImGui::TextColored(theme::kBad, "%s", message.c_str());
        ImGui::PopTextWrapPos();
    }

    ImGui::End();
    return result;
}

SaveSelectResult DrawSaveSelect(Screen& screen, const fs::path& saves_dir, std::string& message) {
    SaveListUiState& ui = g_saves;
    if (ImGui::GetFrameCount() != ui.drawn_frame + 1) {
        ui = {};
        ui.slots = list_saves(saves_dir);
        message.clear();
    }
    ui.drawn_frame = ImGui::GetFrameCount();
    if (ui.naming_new_game)
        return DrawNewGamePage(ui, message);

    SaveSelectResult result;
    // Changes to the list wait until it has been drawn.
    std::optional<fs::path> copy_from;
    bool commit_rename = false;

    BeginFullscreenPage("##save_select");
    DrawPageStarfield();
    const float fh = ImGui::GetFrameHeight();
    const float width = std::min(ImGui::GetContentRegionAvail().x, fh * 32.0f);
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - width) * 0.5f);
    ImGui::BeginChild("##saves", ImVec2(width, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);

    theme::SectionHeading("Saves");
    if (theme::PrimaryButton("New game")) {
        ui.naming_new_game = true;
        std::snprintf(ui.new_game_name, sizeof ui.new_game_name, "%s", next_default_name(ui.slots).c_str());
        ui.focus_new_game_name = true;
        message.clear();
    }
    ImGui::SameLine();
    const bool popup_open = ImGui::IsPopupOpen(kDeletePopup);
    if (theme::Button("Back") || (!popup_open && ShortcutPressed(ImGuiKey_Escape)))
        screen = Screen::MainMenu;
    if (!message.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(theme::kBad, "%s", message.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::Spacing();

    if (ui.slots.empty())
        ImGui::TextColored(theme::kTextDim, "No saves yet: start a new game.");
    const ImGuiTableFlags table_flags =
        ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingFixedFit;
    if (!ui.slots.empty() && ImGui::BeginTable("##save_table", 4, table_flags)) {
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Last saved");
        ImGui::TableSetupColumn("Played");
        ImGui::TableSetupColumn("##actions");
        ImGui::TableHeadersRow();
        for (const SaveSlot& slot : ui.slots) {
            ImGui::PushID(slot.path.string().c_str());
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            if (!slot.header) {
                // Unreadable: it can only be deleted.
                ImGui::AlignTextToFramePadding();
                ImGui::TextColored(theme::kTextDim, "%s", slot.path.filename().string().c_str());
                ImGui::SameLine();
                theme::HelpMarker(("Can't be loaded: " + slot.error).c_str());
                ImGui::TableNextColumn();
                ImGui::TableNextColumn();
                ImGui::TableNextColumn();
                if (theme::DangerSmallButton("Delete")) {
                    ui.deleting = slot.path;
                    ui.deleting_name = slot.path.filename().string();
                }
                ImGui::PopID();
                continue;
            }
            const SaveHeader& header = *slot.header;

            if (ui.renaming == slot.path) {
                if (ui.focus_name) {
                    ImGui::SetKeyboardFocusHere();
                    ui.focus_name = false;
                }
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::InputText("##name", ui.new_name, sizeof ui.new_name,
                                     ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll))
                    commit_rename = true;
                else if (ImGui::IsItemDeactivated())
                    ui.renaming.reset();  // Escape, or clicked elsewhere
            } else {
                // The whole row: double-click to load.
                ImGui::Selectable(header.name.c_str(), false,
                                  ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap |
                                      ImGuiSelectableFlags_AllowDoubleClick,
                                  ImVec2(0.0f, fh));
                if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                    result = {SaveSelectResult::Action::Load, slot.path, {}};
            }
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(FormatSavedAt(header.saved_at).c_str());
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(FormatPlayed(header.played).c_str());

            ImGui::TableNextColumn();
            if (theme::SmallButton("Load"))
                result = {SaveSelectResult::Action::Load, slot.path, {}};
            ImGui::SameLine();
            if (theme::SmallButton("Rename")) {
                ui.renaming = slot.path;
                std::snprintf(ui.new_name, sizeof ui.new_name, "%s", header.name.c_str());
                ui.focus_name = true;
            }
            ImGui::SameLine();
            if (theme::SmallButton("Copy"))
                copy_from = slot.path;
            ImGui::SameLine();
            if (theme::DangerSmallButton("Delete")) {
                ui.deleting = slot.path;
                ui.deleting_name = header.name;
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    // Opened here, not in the row, so the popup's ID doesn't depend on it.
    if (ui.deleting && !popup_open)
        ImGui::OpenPopup(kDeletePopup);
    bool refresh = false;
    if (ImGui::BeginPopupModal(kDeletePopup, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        theme::DecorateWindow();
        ImGui::Text("Delete \"%s\"? This can't be undone.", ui.deleting_name.c_str());
        ImGui::Spacing();
        bool close = false;
        if (theme::DangerButton("Delete")) {
            std::string error;
            message = !ui.deleting || delete_save(*ui.deleting, error) ? "" : "Couldn't delete it: " + error;
            refresh = close = true;
        }
        ImGui::SameLine();
        if (theme::Button("Cancel") || ShortcutPressed(ImGuiKey_Escape))
            close = true;
        if (close) {
            ui.deleting.reset();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    if (commit_rename && ui.renaming) {
        const std::string name = Trimmed(ui.new_name);
        std::string error;
        if (name.empty())
            message = "A save needs a name.";
        else
            message = rename_save(*ui.renaming, name, error) ? "" : "Couldn't rename it: " + error;
        ui.renaming.reset();
        refresh = true;
    }
    if (copy_from) {
        std::string error;
        message = copy_save(saves_dir, *copy_from, error) ? "" : "Couldn't copy it: " + error;
    }
    if (refresh || copy_from)
        ui.slots = list_saves(saves_dir);

    ImGui::EndChild();
    ImGui::End();
    return result;
}

const char* ui::SettingsHeading(SettingsPage page) {
    return page == SettingsPage::Keys ? "Keyboard controls" : "Settings";
}

// The UI scale slider, `width` wide, in steps of 5%. It applies the new
// scale only when let go: resizing the UI mid-drag would move the slider out
// from under the mouse.
static void UiScaleSlider(float width) {
    static int percent = 100;  // shown, while dragged
    static bool dragging = false;
    if (!dragging)
        percent = static_cast<int>(std::lround(theme::UiScale() * 100.0f));
    ImGui::SetNextItemWidth(width);
    if (ImGui::SliderInt("UI scale", &percent, static_cast<int>(kUiScaleMin * 100.0f),
                         static_cast<int>(kUiScaleMax * 100.0f), "%d%%", ImGuiSliderFlags_AlwaysClamp))
        percent = (percent + 2) / 5 * 5;
    dragging = ImGui::IsItemActive();
    ImGui::SetItemTooltip("The size of the menus, panels and text, on top of the display's own scaling");
    if (ImGui::IsItemDeactivatedAfterEdit())
        theme::SetUiScale(static_cast<float>(percent) / 100.0f);
}

void ui::DrawSettingsPage(SettingsPage& page, ImVec2 button_size, float keys_height) {
    if (page == SettingsPage::Keys) {
        DrawKeyBindings(keys_height);
        return;
    }
    // The sliders line up, after the widest label.
    const float slider_w =
        button_size.x - ImGui::CalcTextSize("UI scale").x - ImGui::GetStyle().ItemInnerSpacing.x;
    theme::SubHeading("Graphics");
    UiScaleSlider(slider_w);
    ImGui::Spacing();
    theme::SubHeading("Volume");
    VolumeSliders(slider_w);
    ImGui::Spacing();
    if (theme::Button("Keyboard controls", button_size))
        page = SettingsPage::Keys;
}

void DrawSettings(Screen& screen) {
    BeginFullscreenPage("##settings");
    DrawPageStarfield();
    const float fh = ImGui::GetFrameHeight();
    const float width = std::min(ImGui::GetContentRegionAvail().x, fh * 32.0f);
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - width) * 0.5f);
    ImGui::BeginChild("##settings_page", ImVec2(width, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);

    // The page shown; the first again each time the screen is left.
    static SettingsPage page = SettingsPage::Main;
    theme::SectionHeading(SettingsHeading(page));
    // Escape is the key list's while it waits for a key. Back turns the
    // page after it is drawn, so a click that gives up on a new key does so.
    const bool back = theme::Button("Back") || (!CapturingKey() && ShortcutPressed(ImGuiKey_Escape));
    ImGui::Spacing();
    // The key list takes the rest of the page, but for the lines under it.
    DrawSettingsPage(page, ImVec2(fh * 12.0f, fh * 1.6f),
                     std::max(fh * 6.0f, ImGui::GetContentRegionAvail().y - fh * 4.0f));
    if (back) {
        if (page == SettingsPage::Keys) {
            page = SettingsPage::Main;
        } else {
            screen = Screen::MainMenu;
        }
    }

    ImGui::EndChild();
    ImGui::End();
}

void DrawCredits(Screen& screen) {
    BeginFullscreenPage("##credits");
    DrawPageStarfield();
    const float width = std::min(ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight() * 32.0f);
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - width) * 0.5f);
    ImGui::BeginChild("##credits_list", ImVec2(width, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);

    theme::SectionHeading("Credits");
    if (theme::Button("Back") || ShortcutPressed(ImGuiKey_Escape))
        screen = Screen::MainMenu;
    ImGui::Spacing();

    const ImGuiTableFlags table_flags =
        ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingFixedFit;
    if (ImGui::BeginTable("##credits_table", 4, table_flags)) {
        ImGui::TableSetupColumn("Name");
        ImGui::TableSetupColumn("Used for", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("By");
        ImGui::TableSetupColumn("License");
        ImGui::TableHeadersRow();
        for (const Credit& credit : kCredits) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(credit.name);
            ImGui::TableNextColumn();
            ImGui::TextColored(theme::kTextDim, "%s", credit.used_for);
            ImGui::TableNextColumn();
            ImGui::TextColored(theme::kTextDim, "%s", credit.author);
            ImGui::TableNextColumn();
            ImGui::TextColored(theme::kTextDim, "%s", credit.license);
        }
        ImGui::EndTable();
    }

    ImGui::EndChild();
    ImGui::End();
}
