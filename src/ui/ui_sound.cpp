// ui_sound.cpp — what the game sounds like: which sound plays for what the
// player does and for what happens in the simulation, and the music. audio/audio.h does the playing.
//
// Three sources:
//   - The player's actions: the code handling one calls PlayUi() with its
//     sound (placing a building, a failed click, switching ships...).
//   - Anything else clicked: PlayFrameSounds() clicks for a press on any
//     widget that played nothing of its own, so every button sounds without
//     each one asking.
//   - The simulation's events (sim/events.h), taken once a frame: a ship's
//     own business (cargo, crafting, engines) is heard only on that ship;
//     the fleet's big moments (deliveries, resources running out) anywhere.
#include "ui/ui_internal.h"
#include "ui/ui.h"

#include "audio/audio.h"
#include "audio/sounds.h"

#include <optional>
#include <utility>

namespace ui {

namespace {

using audio::Sound;

// A UI sound was played this frame (PlayUi), so the generic click stays out.
bool g_played_ui_sound = false;

// The left mouse press in progress: whether it began on a widget, and
// whether anything played a sound of its own since (the generic click is
// left out if so).
struct Press {
    bool on_item = false;
    bool sounded = false;
};
Press g_press;

// Where an event is heard (see the top of this file).
enum class Heard {
    Anywhere,
    OnShownShip,    // only for the ship on screen
};

// The sound an event makes: which, how loud, and where it's heard.
struct Cue {
    Sound sound;
    float gain = 1.0f;
    Heard heard = Heard::Anywhere;
};

// What `e` sounds like, and where it's heard; nullopt for silence.
std::optional<Cue> CueFor(const Event& e) {
    switch (e.kind) {
    case EventKind::DeliveryComplete:  return Cue{Sound::GameDeliveryComplete, 1.0f, Heard::Anywhere};
    case EventKind::ThrustersCharged:  return Cue{Sound::GameThrustersCharged, 1.0f, Heard::OnShownShip};
    case EventKind::Jumped:            return Cue{Sound::GameJump, 1.0f, Heard::OnShownShip};
    case EventKind::Arrived:           return std::nullopt;
    case EventKind::GhostBuilt:        return Cue{Sound::BuildPlace, 0.5f, Heard::OnShownShip};
    case EventKind::MarkRemoved:       return Cue{Sound::BuildRemove, 0.5f, Heard::OnShownShip};
    case EventKind::ReservesLow:       return Cue{Sound::UiError, 0.5f, Heard::Anywhere};
    case EventKind::ReservesGone:      return Cue{Sound::UiError, 0.7f, Heard::Anywhere};
    case EventKind::TutorialStepDone:  return Cue{Sound::GameTutorialStep, 1.0f, Heard::Anywhere};
    }
    return std::nullopt;
}

}  // namespace

void PlayUi(audio::Sound sound, float gain) {
    audio::Play(sound, gain);
    g_played_ui_sound = true;
}

bool SoundCheckbox(const char* label, bool* v) {
    if (!ImGui::Checkbox(label, v))
        return false;
    PlayUi(*v ? Sound::UiToggleOn : Sound::UiToggleOff);
    return true;
}

void VolumeSliders(float width) {
    audio::Volumes v = audio::GetVolumes();
    // As percentages, which read better than fractions.
    const auto slider = [&](const char* label, float& volume) {
        int percent = static_cast<int>(volume * 100.0f + 0.5f);
        ImGui::SetNextItemWidth(width);
        const bool changed = ImGui::SliderInt(label, &percent, 0, 100, "%d%%");
        if (changed)
            volume = static_cast<float>(percent) / 100.0f;
        return changed;
    };
    bool changed = slider("Effects", v.effects);
    // Let go of the effects slider: a sound at the new volume, to judge it by.
    const bool try_effects = ImGui::IsItemDeactivatedAfterEdit();
    changed |= slider("Music", v.music);
    if (changed)
        audio::SetVolumes(v);
    if (try_effects)
        PlayUi(Sound::UiConfirm);
}

void PlayEventSounds(const World& world, const std::vector<Event>& events) {
    // The ship on screen, if it's still there (it may have just been lost).
    const FleetShip* shown = world.get_fleet().find(g_fleet.current);
    bool step_done = false;  // several tutorial steps done at once sound as one
    bool reserves = false;   // and so do several ores running low or out
    for (const Event& e : events) {
        const std::optional<Cue> cue = CueFor(e);
        if (!cue)
            continue;
        if (e.kind == EventKind::TutorialStepDone && std::exchange(step_done, true))
            continue;
        if ((e.kind == EventKind::ReservesLow || e.kind == EventKind::ReservesGone) && std::exchange(reserves, true))
            continue;
        if (cue->heard == Heard::OnShownShip && (!shown || shown->id != e.ship))
            continue;
        audio::Play(cue->sound, cue->gain);
    }
}

}  // namespace ui

using namespace ui;

void PlayFrameSounds() {
    // The music: the calm tracks, which audio shuffles and crossfades
    // between.
    audio::PlayMusic(audio::MusicMood::Calm);

    // A press on any widget clicks when it is let go, unless something played
    // its own sound between press and release: most widgets (buttons,
    // checkboxes) act on the release, others (the grid) on the press or
    // while dragging. Typing ticks.
    const ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        g_press.on_item = ImGui::IsAnyItemActive();
        g_press.sounded = false;
    }
    g_press.sounded |= g_played_ui_sound;
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        if (g_press.on_item && !g_press.sounded)
            audio::Play(Sound::UiClick);
        g_press = {};
    }
    if (io.WantTextInput && !io.InputQueueCharacters.empty())
        audio::Play(Sound::UiType);
    g_played_ui_sound = false;
}
