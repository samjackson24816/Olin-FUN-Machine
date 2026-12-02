// audio_probe: DRAFT. Checks whether miniaudio can do everything the machine's audio needs,
// directly on the Pi and its speakers, with no ROS involved.
//
// It tests the same rules the clip_player node must follow
// (src/fun_interfaces/action/PlayClip.action and msg/SoundLoop.msg):
//   - one voice clip at a time; a new clip replaces the old one at once; cancel stops it
//   - sound effects play on top of the voice clip without cutting it off
//   - a looping sound repeats with no gap, and its volume can change while it plays
//     (the Sliders scene crossfades "nooo" into "yeesss" this way)
//   - fades, and many sounds at once without using too much CPU
//
// It makes its own test sounds (plain tones), so you need no recordings. Pass --wav to also
// play one of your real voice lines.
//
// ---- Run it with the scripts in this folder ----
//   tools/audio_probe/run_pi.sh [--list | --device N | --only N | --wav FILE | --no-prompt]
//   tools/audio_probe/run_mac.sh [same options]
// They download miniaudio.h (one header, https://miniaud.io/docs/manual/index.html) into
// .build/ and compile this file. See README.md.
//
// By hand, with miniaudio.h next to this file:
//   Pi:   g++ -std=c++17 -O2 audio_probe.cpp -o audio_probe -ldl -lpthread -lm
//   Mac:  c++ -std=c++17 -O2 audio_probe.cpp -o audio_probe \
//           -framework CoreAudio -framework AudioToolbox -framework CoreFoundation
//
// Options: --list (devices), --device N, --only N (test 1-9), --wav FILE, --no-prompt
//
// Volume: start with the speakers low. Test 9 plays many sounds at once.

#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#include <sys/resource.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

constexpr ma_uint32 kRate = 48000;

// ---------------------------------------------------------------- small helpers

static bool g_ask = true;
static std::vector<std::pair<std::string, std::string>> g_results;

static void sleep_ms(int ms) {std::this_thread::sleep_for(std::chrono::milliseconds(ms));}

static double ms_since(Clock::time_point t) {
  return std::chrono::duration<double, std::milli>(Clock::now() - t).count();
}

static void header(int n, const char * title) {printf("\n=== Test %d: %s\n", n, title);}

// Ask a human whether it sounded right, and record the answer.
static void check(const std::string & name, const char * question) {
  if (!g_ask) {
    g_results.push_back({name, "not asked"});
    return;
  }
  printf("   ? %s [y/n] ", question);
  fflush(stdout);
  std::string line;
  std::getline(std::cin, line);
  g_results.push_back({name, (!line.empty() && (line[0] == 'y' || line[0] == 'Y')) ? "PASS" : "FAIL"});
}

// Write a mono 16-bit WAV with a sine tone. With a whole number of cycles in the clip
// (hz * seconds is an integer) the end joins the start exactly, so a perfect loop is
// silent at the seam and any click you hear comes from the player, not the file.
static std::string write_tone(const fs::path & dir, const char * name, double hz, double seconds, float amp) {
  const std::string path = (dir / name).string();
  ma_encoder_config cfg = ma_encoder_config_init(ma_encoding_format_wav, ma_format_s16, 1, kRate);
  ma_encoder enc;
  if (ma_encoder_init_file(path.c_str(), &cfg, &enc) != MA_SUCCESS) {
    printf("   cannot write %s\n", path.c_str());
    std::exit(1);
  }
  const ma_uint64 frames = static_cast<ma_uint64>(kRate * seconds);
  std::vector<int16_t> pcm(frames);
  for (ma_uint64 i = 0; i < frames; ++i) {
    pcm[i] = static_cast<int16_t>(32767.0 * amp * std::sin(2.0 * M_PI * hz * i / kRate));
  }
  ma_uint64 written = 0;
  ma_encoder_write_pcm_frames(&enc, pcm.data(), frames, &written);
  ma_encoder_uninit(&enc);
  return path;
}

using Sound = std::unique_ptr<ma_sound, void (*)(ma_sound *)>;

static void destroy_sound(ma_sound * s) {
  ma_sound_uninit(s);
  delete s;
}

static Sound load(ma_engine & engine, const std::string & path, bool loop, ma_uint32 flags = MA_SOUND_FLAG_DECODE) {
  Sound s(new ma_sound, destroy_sound);
  if (ma_sound_init_from_file(&engine, path.c_str(), flags, nullptr, nullptr, s.get()) != MA_SUCCESS) {
    printf("   cannot load %s\n", path.c_str());
    std::exit(1);
  }
  ma_sound_set_looping(s.get(), loop ? MA_TRUE : MA_FALSE);
  return s;
}

// What the clip_player rule "canceled: stop as soon as possible" should do: a very short
// fade to silence first, so the cut does not pop.
static double stop_with_fade(ma_sound * s, int fade_ms = 20) {
  const auto t = Clock::now();
  ma_sound_set_fade_in_milliseconds(s, -1.0f, 0.0f, fade_ms);
  sleep_ms(fade_ms + 5);
  ma_sound_stop(s);
  return ms_since(t);
}

static void wait_until_end(ma_sound * s, int timeout_ms = 15000) {
  const auto t = Clock::now();
  while (!ma_sound_at_end(s) && ms_since(t) < timeout_ms) {sleep_ms(5);}
}

// ---------------------------------------------------------------- the tests

struct Files {
  std::string voice_a, voice_b, sfx, loop_no, loop_yes, user_wav;
};

static void test_device(ma_engine & engine) {
  header(1, "Device and buffer size");
  ma_device * dev = ma_engine_get_device(&engine);
  const double buffer_ms = 1000.0 * dev->playback.internalPeriodSizeInFrames * dev->playback.internalPeriods /
    dev->playback.internalSampleRate;
  printf("   device : %s\n", dev->playback.name);
  printf("   rate   : %u Hz, %u channel(s), backend %s\n", ma_engine_get_sample_rate(&engine),
    ma_engine_get_channels(&engine), ma_get_backend_name(dev->pContext->backend));
  printf("   buffer : %u frames x %u = %.1f ms (the least delay between 'play' and sound)\n",
    dev->playback.internalPeriodSizeInFrames, dev->playback.internalPeriods, buffer_ms);
  printf("   target : whole 'lever pull to first sound' under 200 ms, so this should be well below that\n");
  g_results.push_back({"1 buffer", buffer_ms < 100.0 ? "PASS" : "FAIL (buffer over 100 ms)"});
}

static void test_single_clip(ma_engine & engine, const Files & f) {
  header(2, "Play one clip, and how long loading takes");
  printf("   You should hear a 440 Hz beep for 1 s (preloaded in RAM).\n");

  const auto t_load = Clock::now();
  Sound decoded = load(engine, f.sfx, false, MA_SOUND_FLAG_DECODE);
  const double load_ms = ms_since(t_load);

  const auto t_start = Clock::now();
  ma_sound_start(decoded.get());
  const double start_ms = ms_since(t_start);
  printf("   load into RAM: %.2f ms, start() call: %.2f ms\n", load_ms, start_ms);
  wait_until_end(decoded.get());
  g_results.push_back({"2 start call", start_ms < 10.0 ? "PASS" : "FAIL (start() over 10 ms)"});
  check("2 beep", "Did you hear one clean beep?");

  const auto t_stream = Clock::now();
  Sound streamed = load(engine, f.sfx, false, MA_SOUND_FLAG_STREAM);
  printf("   streamed from disk: load %.2f ms (compare: preloading is better for short lines)\n",
    ms_since(t_stream));
  ma_sound_start(streamed.get());
  wait_until_end(streamed.get());

  if (!f.user_wav.empty()) {
    printf("   Playing your clip: %s\n", f.user_wav.c_str());
    Sound clip = load(engine, f.user_wav, false);
    ma_sound_start(clip.get());
    wait_until_end(clip.get(), 60000);
    check("2 your clip", "Did your clip sound right (no hiss, no wrong speed)?");
  }
}

static void test_interrupt(ma_engine & engine, const Files & f) {
  header(3, "A new voice clip replaces the old one (PlayClip: new goal aborts the old)");
  printf("   440 Hz starts, after 1 s it must be cut off and 660 Hz must take over.\n");
  Sound a = load(engine, f.voice_a, false);
  Sound b = load(engine, f.voice_b, false);
  ma_sound_start(a.get());
  sleep_ms(1000);
  const auto t = Clock::now();
  stop_with_fade(a.get());
  ma_sound_start(b.get());
  printf("   switch took %.1f ms (includes a 20 ms fade-out)\n", ms_since(t));
  wait_until_end(b.get());
  check("3 interrupt", "Did 440 Hz stop at about 1 s, 660 Hz play after it, and no pop between?");

  printf("   Cancel: 660 Hz starts and must stop after 0.5 s.\n");
  ma_sound_seek_to_pcm_frame(b.get(), 0);
  ma_sound_start(b.get());
  sleep_ms(500);
  const double stop_ms = stop_with_fade(b.get());
  printf("   cancel took %.1f ms\n", stop_ms);
  sleep_ms(500);
  check("3 cancel", "Did it stop cleanly and stay silent?");
}

static void test_mix(ma_engine & engine, const Files & f) {
  header(4, "Sound effects on top of a voice clip");
  printf("   440 Hz plays for 3 s; three short 880 Hz beeps play over it. The voice must not break.\n");
  Sound voice = load(engine, f.voice_a, false);
  ma_sound_set_volume(voice.get(), 0.6f);
  ma_sound_start(voice.get());
  std::vector<Sound> beeps;
  for (int i = 0; i < 3; ++i) {
    sleep_ms(500);
    beeps.push_back(load(engine, f.sfx, false));
    ma_sound_start(beeps.back().get());
  }
  wait_until_end(voice.get());
  check("4 mixing", "Did the low tone keep going, with three beeps over it, without cuts or crackles?");
}

static void test_loop(ma_engine & engine, const Files & f) {
  header(5, "Gapless loop");
  printf("   A 2 s tone loops for 8 s (three seams). Listen at 2, 4 and 6 s for any click or gap.\n");
  Sound loop = load(engine, f.loop_no, true);
  ma_sound_start(loop.get());
  sleep_ms(8000);
  stop_with_fade(loop.get());
  check("5 loop", "Was it one steady tone with no clicks or gaps at the seams?");
}

static void test_crossfade(ma_engine & engine, const Files & f) {
  header(6, "Live volume: crossfade like the Sliders scene (SoundLoop)");
  printf("   Two loops start. Over 4 s the low tone (nooo) fades out as the high tone (yeesss) fades in.\n");
  Sound no = load(engine, f.loop_no, true);
  Sound yes = load(engine, f.loop_yes, true);
  ma_sound_set_volume(no.get(), 1.0f);
  ma_sound_set_volume(yes.get(), 0.0f);
  ma_sound_start(no.get());
  ma_sound_start(yes.get());

  // The brain sends a new volume about 30 times a second.
  double worst_call_ms = 0.0;
  const int steps = 4000 / 33;
  for (int i = 0; i <= steps; ++i) {
    const float x = static_cast<float>(i) / steps;
    const auto t = Clock::now();
    ma_sound_set_volume(no.get(), 1.0f - x);
    ma_sound_set_volume(yes.get(), x);
    worst_call_ms = std::max(worst_call_ms, ms_since(t));
    sleep_ms(33);
  }
  printf("   slowest set_volume pair: %.3f ms\n", worst_call_ms);
  sleep_ms(500);

  // volume == 0 means stop (SoundLoop rule); here we stop 'no', which is already silent.
  stop_with_fade(no.get());
  stop_with_fade(yes.get());
  check("6 crossfade", "Did the pitch blend smoothly from low to high, with no steps or zipper noise?");
}

static void test_fades(ma_engine & engine, const Files & f) {
  header(7, "Fade in and fade out (alarm stops, slider drone starts)");
  printf("   Loop fades in over 1 s, holds 1 s, then fades out over 1.5 s.\n");
  Sound s = load(engine, f.loop_yes, true);
  ma_sound_set_volume(s.get(), 0.0f);
  ma_sound_start(s.get());
  ma_sound_set_fade_in_milliseconds(s.get(), 0.0f, 1.0f, 1000);
  sleep_ms(2000);
  ma_sound_set_fade_in_milliseconds(s.get(), -1.0f, 0.0f, 1500);
  sleep_ms(1600);
  ma_sound_stop(s.get());
  check("7 fades", "Did it ramp up and down smoothly?");
}

static void test_restart(ma_engine & engine, const Files & f) {
  header(8, "Same clip again, fast (mashing the blue button)");
  printf("   Eight beeps, 150 ms apart, each starting while the last still plays.\n");
  std::vector<Sound> beeps;
  const auto t = Clock::now();
  for (int i = 0; i < 8; ++i) {
    beeps.push_back(load(engine, f.sfx, false));
    ma_sound_start(beeps.back().get());
    sleep_ms(150);
  }
  printf("   load + start of 8 clips: %.1f ms total, minus the 8 x 150 ms waits\n", ms_since(t));
  sleep_ms(1200);
  check("8 mashing", "Did every press give a beep, on time, with no missed or late ones?");
}

static void test_stress(ma_engine & engine, const Files & f) {
  header(9, "Many sounds at once, and CPU use");
  printf("   20 quiet loops for 6 s. Listen for dropouts, crackles or stutter.\n");
  const std::string files[] = {f.voice_a, f.voice_b, f.loop_no, f.loop_yes};
  std::vector<Sound> sounds;
  for (int i = 0; i < 20; ++i) {
    sounds.push_back(load(engine, files[i % 4], true));
    ma_sound_set_volume(sounds.back().get(), 0.04f);
  }
  auto cpu_seconds = [] {
    rusage u;
    getrusage(RUSAGE_SELF, &u);
    return u.ru_utime.tv_sec + u.ru_stime.tv_sec + (u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1e6;
  };
  const double cpu0 = cpu_seconds();
  const auto t0 = Clock::now();
  for (auto & s : sounds) {ma_sound_start(s.get());}
  sleep_ms(6000);
  const double percent = 100.0 * (cpu_seconds() - cpu0) / (ms_since(t0) / 1000.0);
  for (auto & s : sounds) {ma_sound_stop(s.get());}
  printf("   CPU use: %.1f%% of one core\n", percent);
  g_results.push_back({"9 cpu", percent < 25.0 ? "PASS" : "FAIL (over 25% of one core)"});
  check("9 stress", "Was it free of dropouts and crackles?");
}

// ---------------------------------------------------------------- main

int main(int argc, char ** argv) {
  bool list_only = false;
  int device_index = -1;
  int only = 0;
  std::string user_wav;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--list") {list_only = true;}
    else if (a == "--no-prompt") {g_ask = false;}
    else if (a == "--device" && i + 1 < argc) {device_index = std::atoi(argv[++i]);}
    else if (a == "--only" && i + 1 < argc) {only = std::atoi(argv[++i]);}
    else if (a == "--wav" && i + 1 < argc) {user_wav = argv[++i];}
    else {
      printf("unknown option: %s (see the comment at the top of this file)\n", a.c_str());
      return 1;
    }
  }

  ma_context context;
  if (ma_context_init(nullptr, 0, nullptr, &context) != MA_SUCCESS) {
    printf("cannot start the audio backend (on the Pi: is ALSA installed? try `aplay -l`)\n");
    return 1;
  }
  ma_device_info * playback = nullptr;
  ma_uint32 playback_count = 0;
  ma_context_get_devices(&context, &playback, &playback_count, nullptr, nullptr);
  printf("Output devices (%s backend):\n", ma_get_backend_name(context.backend));
  for (ma_uint32 i = 0; i < playback_count; ++i) {
    printf("  %u: %s%s\n", i, playback[i].name, playback[i].isDefault ? "  (default)" : "");
  }
  if (list_only) {
    ma_context_uninit(&context);
    return 0;
  }

  ma_engine_config cfg = ma_engine_config_init();
  cfg.pContext = &context;
  if (device_index >= 0) {
    if (device_index >= static_cast<int>(playback_count)) {
      printf("no device %d\n", device_index);
      return 1;
    }
    cfg.pPlaybackDeviceID = &playback[device_index].id;
  }
  ma_engine engine;
  if (ma_engine_init(&cfg, &engine) != MA_SUCCESS) {
    printf("cannot open the output device\n");
    return 1;
  }

  const fs::path dir = fs::temp_directory_path() / "audio_probe";
  fs::create_directories(dir);
  Files f;
  f.voice_a = write_tone(dir, "voice_a.wav", 440.0, 3.0, 0.4f);
  f.voice_b = write_tone(dir, "voice_b.wav", 660.0, 3.0, 0.4f);
  f.sfx = write_tone(dir, "sfx.wav", 880.0, 1.0, 0.4f);
  f.loop_no = write_tone(dir, "loop_no.wav", 220.0, 2.0, 0.4f);
  f.loop_yes = write_tone(dir, "loop_yes.wav", 330.0, 2.0, 0.4f);
  f.user_wav = user_wav;

  const auto run = [&](int n) {return only == 0 || only == n;};
  if (run(1)) {test_device(engine);}
  if (run(2)) {test_single_clip(engine, f);}
  if (run(3)) {test_interrupt(engine, f);}
  if (run(4)) {test_mix(engine, f);}
  if (run(5)) {test_loop(engine, f);}
  if (run(6)) {test_crossfade(engine, f);}
  if (run(7)) {test_fades(engine, f);}
  if (run(8)) {test_restart(engine, f);}
  if (run(9)) {test_stress(engine, f);}

  printf("\n=== Summary\n");
  for (const auto & [name, status] : g_results) {printf("   %-14s %s\n", name.c_str(), status.c_str());}

  ma_engine_uninit(&engine);
  ma_context_uninit(&context);
  fs::remove_all(dir);
  return 0;
}
