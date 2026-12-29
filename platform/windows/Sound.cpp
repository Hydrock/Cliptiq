#include "Sound.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#ifdef CLIPTIQ_TEST_SOUND_PLAYBACK
extern "C" BOOL WINAPI cliptiq_test_play_sound(LPCWSTR, HMODULE, DWORD);
#endif
#endif

namespace cliptiq::windows {
std::vector<unsigned char> sound_wave(bool paste, unsigned volume, unsigned pair) {
  constexpr unsigned rate = 16000;
  const unsigned count = paste ? 1760 : 1280; // 110 / 80 ms
  std::vector<unsigned char> wave(44 + count * 2, 0);
  auto word = [&](unsigned pos, unsigned value, unsigned bytes) {
    for (unsigned i = 0; i < bytes; ++i)
      wave[pos + i] = static_cast<unsigned char>(value >> (8 * i));
  };
  auto tag = [&](unsigned pos, const char* s) {
    for (unsigned i = 0; i < 4; ++i) wave[pos + i] = s[i];
  };
  tag(0, "RIFF"); word(4, unsigned(wave.size()) - 8, 4);
  tag(8, "WAVE"); tag(12, "fmt "); word(16, 16, 4);
  word(20, 1, 2); word(22, 1, 2); word(24, rate, 4);
  word(28, rate * 2, 4); word(32, 2, 2); word(34, 16, 2);
  tag(36, "data"); word(40, count * 2, 4);
  constexpr double pi = 3.14159265358979323846;
  const double amplitude = 5500.0 * std::min(volume, 100u) / 100.0;
  for (unsigned i = 0; i < count; ++i) {
    // The window keeps both ends silent.
    const double t = double(i) / rate;
    const double progress = double(i) / (count - 1);
    const double envelope = pair == 1 || pair == 2 ? std::sqrt(progress) : progress;
    const double window = std::sin(pi * envelope);
    double tone;
    if (pair == 1) {
      // Drops sweep in opposite directions with a quick, soft attack.
      const double phase = paste ? 820 * t - 2500 * t * t : 340 * t + 3800 * t * t;
      tone = std::sin(2 * pi * phase) * (1 - progress);
    } else if (pair == 2) {
      // A bell with a brighter partial that fades before the fundamental.
      const double phase = 2 * pi * (paste ? 880 : 1320) * t;
      tone = 0.68 * std::sin(phase) + 0.32 * std::sin(2.71 * phase) * (1 - progress);
    } else if (paste) {
      // Two soft lower pulses with a quiet valley between them.
      const double pulses = std::sin(2 * pi * progress);
      tone = std::sin(2 * pi * 620 * t) * pulses * pulses;
    } else {
      tone = std::sin(2 * pi * (790 * t + 700 * t * t));
    }
    const auto sample = static_cast<std::int16_t>(amplitude * window * window * tone);
    word(44 + i * 2, static_cast<std::uint16_t>(sample), 2);
  }
  return wave;
}

struct NativeSound::State {
#ifdef _WIN32
  using Play = BOOL (WINAPI*)(LPCWSTR, HMODULE, DWORD);
  HMODULE library = nullptr;
  Play play = nullptr;
  bool started = false;
  bool attempted = false;
  unsigned cached_pair = 0;
  unsigned cached_volume = 101;
  std::vector<unsigned char> copy;
  std::vector<unsigned char> paste;
  void stop() { if (play && started) { play(nullptr, nullptr, 0); started = false; } }
  ~State() {
    stop(); // SND_MEMORY storage must survive until playback is stopped.
    if (library) FreeLibrary(library);
  }
#endif
};
NativeSound::NativeSound() = default;
NativeSound::~NativeSound() = default;
void NativeSound::configure(bool copy, bool paste, unsigned volume, unsigned pair) {
  pair_ = pair;
  copy_ = copy;
  paste_ = paste;
  volume_ = std::min(volume, 100u);
}
void NativeSound::play_copy() { if (copy_) play(false, volume_, pair_); }
void NativeSound::play_paste() { if (paste_) play(true, volume_, pair_); }
void NativeSound::preview(bool paste, unsigned volume, unsigned pair) { play(paste, std::min(volume, 100u), pair); }
void NativeSound::play(bool paste, unsigned volume, unsigned pair) {
#ifdef _WIN32
  try {
  if (!volume) return;
  if (!state_) state_ = std::make_unique<State>();
  auto& s = *state_;
  if (!s.attempted) {
    s.attempted = true;
#ifdef CLIPTIQ_TEST_SOUND_PLAYBACK
    s.play = cliptiq_test_play_sound;
#else
    s.library = LoadLibraryExW(L"winmm.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (s.library) s.play = reinterpret_cast<State::Play>(GetProcAddress(s.library, "PlaySoundW"));
#endif
  }
  if (!s.play) return;
  if (s.cached_volume != volume || s.cached_pair != pair) {
    // Allocate first so failure leaves any existing playback storage valid.
    auto copy = sound_wave(false, volume, pair);
    auto paste_wave = sound_wave(true, volume, pair);
    s.stop();
    s.copy.swap(copy);
    s.paste.swap(paste_wave);
    s.cached_volume = volume;
    s.cached_pair = pair;
  }
  const auto& wave = paste ? s.paste : s.copy;
  if (s.play(reinterpret_cast<LPCWSTR>(wave.data()), nullptr,
             SND_MEMORY | SND_ASYNC | SND_NODEFAULT)) {
    s.started = true;
  }
  } catch (...) {
    // Audio is optional: allocation failures must never escape a UI callback.
    // Existing buffers remain valid because replacement is prepared before stop.
  }
#else
  (void)paste;
  (void)volume;
  (void)pair;
#endif
}
} // namespace cliptiq::windows
