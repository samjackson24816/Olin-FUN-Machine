# NOTE
Superseded (2026-12-09). This was the plan before the audio system was built. What was built instead:
`clip_player_node` (`src/fun_hardware/src/clip_player_node.cpp`) plays every clip and sound loop with
mpv through PipeWire to a USB audio adapter (not `aplay`, miniaudio or the 3.5 mm jack, which is off).
Clip IDs map to files in `src/fun_hardware/config/clips.yaml`. Kept for the reasoning behind it.

# What functionality do we need for this

Drafted from [Script.md](Script.md) and the audio node in [Software Plan.md](Software%20Plan.md) (an action server `voice.play`, `aplay` child process, cancel = kill, 3.5 mm jack, 2 speakers). Each feature notes **where the script needs it**. Items marked **(?)** are open questions at the bottom.

## 1. Core playback

- **Play a one-shot clip by ID** (`line_id` → file). Used by everything.
- **Know when it ends.** The brain needs a "finished" event, and also "interrupted" and "failed". The script constantly waits on line end (e.g. "after the line, light up yes/no").
- **Cancel / interrupt a clip immediately.** Script: yes/no pressed during an idle line, lever pulled during the rambling, person walks away mid-sequence.
- **Play several sounds at once (mixing).** Alarm + flashing lights, processing noises under a voice line, button click during a voice line, droning slider loops while a ding plays. `aplay` per clip may already mix if ALSA `dmix` is set up **(?)**
- **Low start latency** (target from the Software Plan: lever pull to first sound under 200 ms). Likely means decoding/preloading clips into RAM rather than starting a process per sound.
- **Set volume** globally and per sound (alarm is "loud", whistles and mutters are quiet).
- **Stop all audio** (reset between visitors, emergency stop, shutdown).

## 2. Voice line behavior (the brain's needs)

- **Voice channel is one-at-a-time.** Starting a new voice line either cancels the current one or queues behind it (choose per call: `interrupt` vs `queue` vs `drop if busy`).
- **Pick randomly from a group.** Many places say "one of the following": startup thanks, "oh we're saved / thank goodness", idle nagging lines. The group name is the ID and the audio system picks the file.
- **No immediate repeats** inside a group (shuffle-bag: use every line once before repeating).
- **Idle line cycling.** "If the person hesitates, occasionally cycle through these lines." Needs: repeat a group every N seconds of silence with some randomness, and stop the moment the person acts. (Could live in the brain instead of the audio node **(?)**.)
- **Gap / pause control** between lines in a sequence (e.g. alarm for a few seconds, then thanks).
- **Voice + video pairing.** Most lines come with a video. Either the audio node plays a line and the display follows, or one "line" asset names both an audio file and a video clip. The "finished" event should be the same one the display waits on. **(?)**

## 3. Sound effects

One-shot SFX, played on their own channel so they never cancel a voice line:

- Alarm (loud, loops during startup, then stops after a few seconds; needs a fade-out so it does not click)
- Button press noise (also fires on every press while mashing the blue button)
- Machine processing noises (dollar eater, looping or long clip)
- Rejected buzzer
- Ding
- Robotic "start" sound
- Victory jingle
- Whistle / "ta ta ta" (these are really idle voice lines, maybe same system as section 2)
- A "Self Destruct Sequence Cancelled" announcement (a voice-type line over the machine voice, a different character voice than the in-screen character?) **(?)**

## 4. Looping sounds and crossfading (Sliders scene)

- **Start / stop a looping sound** that loops *gaplessly* (script says the files are made to loop cleanly, so use sample-accurate looping, not restart the file).
- **Per-sound volume that can change while playing** (needed for fades).
- **Fade in / fade out** over a given time (the "noooo" fades in when a slider moves; alarm fades out).
- **Crossfade between two loops driven by a continuous value** (0 → 1 as the slider nears the target: "no" volume = 1 − x, "yes" volume = x). This is the one feature that is not just "play a file", it needs a real mixer, and the brain needs to send a continuous value several times a second (about 20–50 Hz) **(?)** which is more like a topic than an action.
- Three sliders → three independent "no/yes" pairs playing at once (6 loops), or one blended drone. **(?)**

## 5. Spoken numbers (Reconciliation scene)

- **Chain clips back to back** with no gap or only a tiny one: "one", "hundred", "thousand", "two", "hundred", "four".
- Convert a typed number (up to 16 digits) into a list of clips. Needs a number-to-words function using the recorded set: 1–20, 30, 40 … 90, hundred, thousand, million, billion, trillion, quadrillion. Note the script lists "20,30,…": 21–99 are built from tens + ones ("forty", "two").
- Test the word-building function alone with a table of inputs (0, 15, 100, 101, 158204, 16 digits).
- Edge cases to decide: 0, leading zeros, numbers ≥ 10^18 can't happen with 16 digits (max is just under 10 quadrillion, fine), "and" (skip it, intentionally choppy anyway).
- Interruptible like any other voice line, and still reports one "finished" for the whole sequence.

## 6. Volume mixing rules

- **Ducking:** lower the SFX or loops while a voice line plays (and bring them back after), so voice stays understandable under the alarm and processing noises.
- **Master volume** adjustable at runtime and at startup (the room at the demo will be loud).
- **Per-clip gain** stored in the asset file, so Derek can balance clips without touching code.
- **Limiter / clipping protection** when several loud things overlap.

## 7. Assets and configuration (Derek's side, no code)

- A single file (YAML, like the scenarios) that maps `line_id` → file(s), group, category (voice / sfx / loop), gain, whether it loops, and the matching video.
- One file format everywhere, chosen to make the player simple (WAV, 16- or 44.1 kHz, same sample rate and channels for all, so there is no resampling at runtime).
- Naming convention that matches the script section names (e.g. `startup_thanks_01.wav`).
- A check script that fails if the YAML names a file that does not exist, or a file isn't in the YAML, or the format is wrong.
- A list of every line from the script as a recording checklist (see "Recording checklist" below).

## 8. Integration with the rest of the system

- **Interface to the brain:** action `voice.play` (goal: `line_id`, options; feedback: progress; result: done / interrupted / failed), plus a simpler fire-and-forget `sfx.play`, `loop.start/stop/set_gain`, `audio.stop_all`, `audio.set_volume`. Matches the ROS-style action/topic split in the Software Plan.
- **Events out:** line started, line finished, line interrupted, clip not found, audio device lost.
- **Sim backend on the Mac:** same interface; plays through the laptop speakers (`afplay`) or just logs. Needed so everyone can test scenes without the Pi.
- **Hardware backend on the Pi:** ALSA through the 3.5 mm jack (choose the right device at boot; the Software Plan notes to select it explicitly).
- **Runs on its own thread / process** so a stuck audio call never freezes lever and button handling.

## 9. Reliability

- A missing or broken file should log an error and finish the action as "failed" (the brain skips ahead), never hang the show.
- Recover if the audio device disappears or the process dies (systemd restart; brain knows to resend the current state).
- Soak test: play and cancel clips for hours without leaking memory or leaving zombie processes.
- Never leave the alarm playing: audio stops on shutdown, on reset, and on a timeout.

## 10. Hardware

- 2 speakers (from Derek's trash parts), plus an amplifier? The Pi's 3.5 mm output is low power. **(?)**
- Stereo or mono? Mono is simpler with 2 speakers wired together; stereo allows sound to come from the character's side.
- Noise: motors and solenoids share power with the amp. Watch for hum, may need a separate supply or ground loop isolation.

## Nice to have (cut first)

- Stereo panning (voice from the screen side, SFX from elsewhere).
- Pitch / speed variation on SFX so repeated button presses do not sound identical.
- Subtitles / captions from the line text (display could use them).
- A web page on the Pi to trigger every sound for testing and set levels.
- Microphone input (the character reacting to the visitor's voice or volume).

## Open questions

1. **Library choice.** `aplay` per clip is simplest but can't loop gaplessly, crossfade or duck. Options: SDL2_mixer, miniaudio (single C header, works on Mac and Pi, supports looping, volume, mixing), or PortAudio. This is the biggest decision; it should be tested on the Pi first.
2. Does the audio node own idle-line cycling, or does the brain?
3. Do the audio and video start together from one command, or does the display node own the video and just ask audio for the sound?
4. Is the slider crossfade a continuous topic from the slider node straight to audio, or does the brain sit in the middle?
5. Is the 3.5 mm jack loud and clean enough, or do we need a USB sound card / amp board?
6. How many seconds of preloaded audio fits in RAM (8 GB: fine, but it is worth checking total asset size)?

## Suggested build order

1. Pick the library and play one WAV through the Pi's jack, measure start latency.
2. `voice.play` with done / interrupted result and cancel.
3. SFX channel and mixing with a voice line on top.
4. Random group selection with no repeats.
5. Number speller (pure function, test on Mac).
6. Looping + fades, then the slider crossfade.
7. Ducking and master volume.
8. Asset YAML + check script, then recording checklist handed to Derek.

## Recording checklist (from Script.md)

Voice lines to record: idle (×4), person-detected (×3), press-the-button (×3), hesitation (×4), "don't back away", startup thanks (×3), big problem (×3 + 3 idles + "AH!"), AUGHHH (×4), dollar eater (×~10), armed button (×~10), punch (×~4), sliders (×2), reconciliation (×2), numbers (1–20, tens to 90, hundred … quadrillion).
SFX: alarm, button click, processing, rejected, ding, start, jingle, "no" loop, "yes" loop, "Self Destruct Sequence Cancelled".
