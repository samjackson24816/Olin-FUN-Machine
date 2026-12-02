# Audio probe

A standalone test of the audio library (miniaudio) on the Pi and its speakers. It answers:
can this library do everything the machine's sound needs, before we build the real audio
backend for `clip_player`?

It is separate from the machine's code. It is not a ROS package, nothing else depends on
it, and it uses no ROS, pixi, Docker or Teensy. Deleting this folder removes it.

```
audio_probe  ──►  miniaudio  ──►  ALSA  ──►  3.5 mm jack  ──►  speakers
```

It tests the rules the real player must follow, taken from
`src/fun_interfaces/action/PlayClip.action` and `msg/SoundLoop.msg`:

- One voice clip at a time; a new clip replaces the old one at once; cancel stops it.
- Sound effects play on top of the voice clip without cutting it off.
- A loop repeats with no gap, and its volume changes while it plays (the Sliders
  scene's "nooo" to "yeesss" crossfade).
- Fades, and many sounds at once without too much CPU.

It makes its own test sounds (plain tones), so you need no recordings.

## On the Pi

Keep the speakers low at first. From the project folder:

```bash
tools/audio_probe/run_pi.sh --list
```

Find the 3.5 mm jack in the list (it is usually called "Headphones" or "bcm2835"), then:

```bash
tools/audio_probe/run_pi.sh --device N
```

The first run downloads `miniaudio.h` (about 4 MB) into `tools/audio_probe/.build/`, which
git ignores. It needs a C++ compiler (`sudo apt install build-essential`) and internet.

| Option | Effect |
|---|---|
| `--list` | List the output devices, then exit |
| `--device N` | Use device number N from `--list` |
| `--only N` | Run one test (1-9) |
| `--wav FILE` | Also play a real clip in test 2 (a WAV, MP3 or FLAC voice line) |
| `--no-prompt` | Do not ask questions; only print the numbers |

## On the Mac

```bash
tools/audio_probe/run_mac.sh
```

This only checks that the program works. It says nothing about the Pi's jack, speakers or
CPU. It is called `run_mac.sh`, not `run_sim.sh`, because nothing is simulated.

## The tests

| # | What | How it is judged |
|---|---|---|
| 1 | Device name and buffer size | Buffer under 100 ms (number) |
| 2 | Play one clip; load time; preloaded vs streamed | `start()` under 10 ms (number), then you |
| 3 | A new clip replaces the old; cancel | You |
| 4 | Sound effects over a voice clip | You |
| 5 | Gapless loop (three seams) | You |
| 6 | Crossfade at about 30 volume updates a second | You |
| 7 | Fade in and fade out | You |
| 8 | Eight quick restarts of one clip (button mashing) | You |
| 9 | 20 loops at once | CPU under 25% of one core (number), then you |

The program asks "did it sound right? [y/n]" after most tests and prints a summary table at
the end.

## Reading the results

- **Buffer** is only the software delay. It leaves out the amp and speaker, so judge the
  real delay from lever pull to sound by ear. The target is under 200 ms in total.
- **A click at the loop seam** is the player's fault, not the file's: the test files hold a
  whole number of sine cycles, so they join perfectly.
- **Crackles in test 9, or a high CPU number,** mean the Pi cannot mix this many sounds with
  this setup. Try a larger buffer, or fewer simultaneous loops in the scenes.
- **Hum or buzz that changes when motors run** is a wiring and power problem, not a software
  one. Test with the motors off and on.
- **Silence** on the right device: check the ALSA volume (`alsamixer`) and that the jack is
  the selected output.

## Not tested here

Clip lookup from the YAML file, the ROS action and topic, the number speller, ducking, and
the dashboard. Those come after this passes. The probe covers only whether the library can
do the job.

## Keeping it up to date

All the tests are in `audio_probe.cpp`. If the rules in `PlayClip.action` or
`SoundLoop.msg` change, update the tests to match. The comment at the top of the file lists
the options.
