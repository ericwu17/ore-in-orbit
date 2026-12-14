// audio.cpp — decoding the embedded sounds and mixing them on SDL's audio
// thread (see audio.h).
//
// Every clip is decoded once, at Init(), to mono float samples at the
// mixer's rate (SDL converts whatever the WAV holds), so mixing is a sum.
// The mix goes into an SDL audio stream bound to the default playback
// device, which converts it to whatever the hardware wants. The audio thread
// reads the voices (in the stream's callback, with the stream locked); the
// main thread starts and stops them with the stream locked too.
#include "audio/audio.h"

#include "audio/embedded_sounds.h"
#include "audio/playlist.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace audio {

namespace {

constexpr int kRate = 44100;          // what the mixer runs at (and the effects are made at)
constexpr int kBufferFrames = 1024;  // per device buffer: about 23 ms of latency
constexpr SDL_AudioSpec kMixSpec{.format = SDL_AUDIO_F32, .channels = 1, .freq = kRate};

// A decoded sound: mono float samples at kRate.
struct Clip {
    std::vector<float> samples;
};

// A song playing: where it's got to, how many more times through, and its
// fade.
struct Track {
    const Clip* clip = nullptr;  // null: free
    Music music{};
    std::size_t pos = 0;
    int plays_left = 1;   // counting this time through: at 1, the last
    bool ending = false;  // fading out over its last kSongFadeOutMs
    float level = 0.0f;   // 0 to 1, moving toward `target` by `step` a sample
    float target = 0.0f;  // 1: fading in (or playing), 0: fading out, then freed
    float step = 0.0f;
};
// How far a level moves each sample to cross 0..1 in `ms`.
constexpr float FadeStep(unsigned ms) {
    return 1000.0f / (static_cast<float>(kRate) * static_cast<float>(ms));
}
// The song fades out over the samples before its end.
constexpr std::size_t kSongFadeOutSamples = std::size_t{kRate} * kSongFadeOutMs / 1000;

// A clip playing: where it's got to, and how loud.
struct Voice {
    const Clip* clip = nullptr;  // null: free
    std::size_t pos = 0;
    float gain = 1.0f;
    std::uint64_t started = 0;  // a serial, to find the oldest
};

struct State {
    SDL_AudioStream* stream = nullptr;  // null: no audio, everything is a no-op
    std::array<Clip, kSoundCount> sounds;
    std::array<Clip, kMusicCount> music;

    // Read by the audio thread: changed only with the stream locked.
    std::array<Voice, kMaxVoices> voices;
    std::array<Track, 2> tracks;  // the music: one playing, maybe one fading out
    float effects_gain = 0.0f;
    float music_gain = 0.0f;
    std::array<float, kBufferFrames> mix_buffer{};  // the audio thread's own

    // The main thread's own.
    Volumes volumes;
    std::optional<MusicMood> mood;  // what PlayMusic() last asked for; none: stopped
    Playlist playlist;
    std::array<Uint64, kSoundCount> last_start{};  // SDL_GetTicks() of each sound's last start
    std::uint64_t serial = 0;
};

State g;

// RAII for SDL_LockAudioStream: the stream's callback (the audio thread's
// mixing) doesn't run while held.
class StreamLock {
public:
    StreamLock() { SDL_LockAudioStream(g.stream); }
    ~StreamLock() { SDL_UnlockAudioStream(g.stream); }
    StreamLock(const StreamLock&) = delete;
    StreamLock& operator=(const StreamLock&) = delete;
};

// The embedded WAV at `path`, decoded to a Clip; empty (and reported) if it
// is missing or can't be read.
Clip Decode(const std::string& path) {
    Clip clip;
    const std::span<const unsigned char> file = EmbeddedSound(path);
    SDL_AudioSpec spec;
    Uint8* data = nullptr;
    Uint32 size = 0;
    if (file.empty() || !SDL_LoadWAV_IO(SDL_IOFromConstMem(file.data(), file.size()), true, &spec, &data, &size)) {
        std::printf("Sound %s: %s\n", path.c_str(), file.empty() ? "not embedded" : SDL_GetError());
        return clip;
    }
    Uint8* converted = nullptr;
    int converted_size = 0;
    if (SDL_ConvertAudioSamples(&spec, data, static_cast<int>(size), &kMixSpec, &converted, &converted_size)) {
        const float* samples = reinterpret_cast<const float*>(converted);
        clip.samples.assign(samples, samples + static_cast<std::size_t>(converted_size) / sizeof(float));
    } else {
        std::printf("Sound %s: %s\n", path.c_str(), SDL_GetError());
    }
    SDL_free(converted);
    SDL_free(data);
    return clip;
}

// A volume slider's 0..1 as an amplitude: squared, so the slider's middle
// sounds about half as loud rather than barely quieter.
float Amplitude(float volume) {
    const float v = std::clamp(volume, 0.0f, 1.0f);
    return v * v;
}

// The audio thread: fills out[0..n) with the music and every effect playing.
void Mix(float* out, std::size_t n) {
    std::fill(out, out + n, 0.0f);

    for (Track& t : g.tracks) {
        if (!t.clip)
            continue;
        const std::vector<float>& s = t.clip->samples;
        for (std::size_t i = 0; i < n && t.clip; ++i) {
            if (t.plays_left <= 1 && !t.ending && s.size() - t.pos <= kSongFadeOutSamples) {
                t.ending = true;
                t.target = 0.0f;
                t.step = t.level / static_cast<float>(s.size() - t.pos);  // silent at the end
            }
            if (t.level < t.target)
                t.level = std::min(t.target, t.level + t.step);
            else if (t.level > t.target)
                t.level = std::max(t.target, t.level - t.step);
            out[i] += s[t.pos] * t.level * g.music_gain;
            if (++t.pos == s.size()) {
                t.pos = 0;  // the tracks are made to loop seamlessly
                if (--t.plays_left <= 0)
                    t = Track{};  // the song is over
            }
        }
        if (t.clip && t.target == 0.0f && t.level == 0.0f)
            t = Track{};
    }
    for (Voice& v : g.voices) {
        if (!v.clip)
            continue;
        const std::vector<float>& s = v.clip->samples;
        const std::size_t count = std::min(n, s.size() - v.pos);
        const float gain = v.gain * g.effects_gain;
        for (std::size_t i = 0; i < count; ++i)
            out[i] += s[v.pos + i] * gain;
        v.pos += count;
        if (v.pos >= s.size())
            v.clip = nullptr;
    }
    for (std::size_t i = 0; i < n; ++i)
        out[i] = std::clamp(out[i], -1.0f, 1.0f);
}

// The stream's callback, on the audio thread (with the stream locked): the
// device wants `additional` more bytes, mixed a buffer at a time.
void FeedStream(void*, SDL_AudioStream* stream, int additional, int) {
    std::size_t frames = static_cast<std::size_t>(std::max(additional, 0)) / sizeof(float);
    while (frames > 0) {
        const std::size_t n = std::min(frames, g.mix_buffer.size());
        Mix(g.mix_buffer.data(), n);
        SDL_PutAudioStreamData(stream, g.mix_buffer.data(), static_cast<int>(n * sizeof(float)));
        frames -= n;
    }
}

}  // namespace

bool Init() {
    if (g.stream)
        return true;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        std::printf("No sound: SDL_InitSubSystem(audio): %s\n", SDL_GetError());
        return false;
    }
    // A request, not a promise: the device may pick another buffer size.
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, std::to_string(kBufferFrames).c_str());
    // The default playback device, through a stream that converts the mix
    // (kMixSpec) to whatever the hardware wants. It starts paused.
    g.stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &kMixSpec, FeedStream, nullptr);
    if (!g.stream) {
        std::printf("No sound: SDL_OpenAudioDeviceStream(): %s\n", SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        return false;
    }
    for (int i = 0; i < kSoundCount; ++i)
        g.sounds[static_cast<std::size_t>(i)] = Decode(std::string("sfx/") + kSoundNames[static_cast<std::size_t>(i)] + ".wav");
    for (int i = 0; i < kMusicCount; ++i)
        g.music[static_cast<std::size_t>(i)] = Decode(std::string("music/") + kMusicNames[static_cast<std::size_t>(i)] + ".wav");
    g.playlist = Playlist(std::random_device{}());
    SetVolumes(g.volumes);
    SDL_ResumeAudioStreamDevice(g.stream);
    return true;
}

void Shutdown() {
    if (!g.stream)
        return;
    SDL_DestroyAudioStream(g.stream);  // closes its device too
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    g = State{};
}

void Play(Sound sound, float gain) {
    const std::size_t index = static_cast<std::size_t>(sound);
    if (!g.stream || g.sounds[index].samples.empty())
        return;
    const Uint64 now = SDL_GetTicks();
    if (g.last_start[index] != 0 && now - g.last_start[index] < kRetriggerMs)
        return;
    g.last_start[index] = std::max<Uint64>(now, 1);
    StreamLock lock;
    // A free voice, or else the oldest.
    Voice* voice = &g.voices.front();
    for (Voice& v : g.voices) {
        if (!v.clip) {
            voice = &v;
            break;
        }
        if (v.started < voice->started)
            voice = &v;
    }
    *voice = Voice{.clip = &g.sounds[index], .pos = 0, .gain = gain, .started = ++g.serial};
}

namespace {

// Starts `music` from the top, fading in over `fade_ms`, in a free slot (or
// the quieter one). With the stream locked.
void StartSong(Music music, unsigned fade_ms) {
    Track* slot = &g.tracks.front();
    for (Track& t : g.tracks) {
        if (!t.clip) {
            slot = &t;
            break;
        }
        if (t.level < slot->level)
            slot = &t;
    }
    const Clip* clip = &g.music[static_cast<std::size_t>(music)];
    *slot = Track{.clip = clip->samples.empty() ? nullptr : clip,
                  .music = music,
                  .pos = 0,
                  .plays_left = music_plays(music),
                  .ending = false,
                  .level = 0.0f,
                  .target = 1.0f,
                  .step = FadeStep(fade_ms)};
}

}  // namespace

void PlayMusic(MusicMood mood) {
    if (!g.stream)
        return;
    StreamLock lock;
    if (g.mood != mood) {
        // A new mood: everything playing fades out, and the new mood's
        // music starts now, with no gap.
        const bool was_stopped = !g.mood;
        g.mood = mood;
        Track* resume = nullptr;
        for (Track& t : g.tracks) {
            t.target = 0.0f;
            t.step = std::max(t.step, FadeStep(kCrossfadeMs));
            if (t.clip && !t.ending && music_mood(t.music) == mood)
                resume = &t;
        }
        if (resume) {
            resume->target = 1.0f;
            resume->step = FadeStep(kCrossfadeMs);
        } else {
            StartSong(g.playlist.Next(mood), was_stopped ? kSongFadeInMs : kCrossfadeMs);
        }
        return;
    }
    // The same mood: once the song is over (faded out and freed), the next
    // starts straight away.
    for (const Track& t : g.tracks)
        if (t.clip)
            return;
    StartSong(g.playlist.Next(mood), kSongFadeInMs);
}

void StopMusic() {
    if (!g.stream || !g.mood)
        return;
    g.mood.reset();
    StreamLock lock;
    for (Track& t : g.tracks) {
        t.target = 0.0f;
        t.step = std::max(t.step, FadeStep(kCrossfadeMs));
    }
}

Volumes GetVolumes() {
    return g.volumes;
}

void SetVolumes(const Volumes& volumes) {
    g.volumes = volumes;
    if (!g.stream)
        return;
    StreamLock lock;
    g.effects_gain = Amplitude(volumes.effects);
    g.music_gain = Amplitude(volumes.music);
}

}  // namespace audio
