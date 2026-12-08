# Open questions before the remaining code can be finished

Status as of 2026-12-04. Write each answer under its question, or point to where it now lives.

## Already settled

When [docs/diagrams/diagram_deviations.md](diagrams/diagram_deviations.md) disagrees with an older doc or a wiring PNG, the deviations file wins.

- Button NeoPixels are driven by the Pi on GPIO21 (`button_led_node`), not by the Teensy. Protocol v4.
- The keypad is 4x4, with the characters `123a 456b 789c 0fed`. Column 4 is on Teensy pin 35.
- 3 sliders (A0-A2). The strip has 212 LEDs.
- LED matrix text that does not fit on the 16x32 panel scrolls. `matrix_node` does this; it runs in simulation until question 1 is answered.
- All video and voice recordings exist.

## Limits the code has to stay within

- The Teensy only reports inputs and drives outputs; the Pi makes every decision. Pin numbers live only in `firmware/teensy/pins.h`.
- Teensy 4.1 pins are 3.3 V only. Nothing may put 5 V on them.
- Motor and actuator runs last at most 10 s; a solenoid pulse at most 500 ms. Each new command replaces the run in progress.
- The electromagnet turns on when the Teensy boots and stays on until `MAGNET 0` or `STOP`. `STOP` releases the lever.
- The actuators have no position feedback. Position can only be estimated from run time.
- There is no distance sensor. People are to be detected by a camera on the Pi.
- `button_led_node` needs root (`pixi run setup-pi`). The matrix library must not use the same PWM/PCM hardware as the button LEDs. Onboard audio is off.

## What can be written now, without the answers below

- Connect the brain to the Teensy outputs and inputs it does not use yet: hall sensors, magnet, dollar motor, both actuators, solenoid, `done`, keypad.
- The scenes Startup Sequence, A Big Problem, AUGHHH, Dollar Eater and Armed Button. Every timing, direction and polarity would be a parameter, so tuning needs no code change.
- Fixes to the docs and tools listed at the end.

The camera node, the real audio device setting, the matrix pin mapping and The Punch wait on the answers.

## Questions

### Hardware

#### 1. LED matrix wiring

Is the matrix wired straight to the Pi's GPIO pins, or through an Adafruit HAT/Bonnet? Which GPIO does each of the 13 wires use? The HAT/Bonnet layout uses GPIO21 for latch, which would clash with the button LEDs.

The answer becomes the launch argument `matrix_mapping` (default `regular`, the straight-to-GPIO layout). Then launch with `matrix_hw:=true` to drive the real panel.

**Answer:** The wiring has been tested and works with the rpi-rgb-led-matrix test program below. It uses the library defaults (`rows = 16`, `cols = 32`, created with `CreateFromFlags`). It works with no command-line flags, so the wiring is the library's default `regular` mapping: use `matrix_mapping:=regular` (already the default). No `--led-slowdown-gpio` was needed.

```cpp
// Lights one column at a time, then one row at a time. Press Enter to advance.
#include "led-matrix.h"
#include <cstdio>
using namespace rgb_matrix;
int main(int argc, char **argv) {
  RGBMatrix::Options o; RuntimeOptions r;
  o.rows = 16; o.cols = 32;
  RGBMatrix *m = RGBMatrix::CreateFromFlags(&argc, &argv, &o, &r);
  if (!m) return 1;
  const int W = m->width(), H = m->height();
  char buf[64];
  for (int x = 0; x < W; ++x) {
    m->Clear();
    for (int y = 0; y < H; ++y) m->SetPixel(x, y, 255, 255, 255);
    m->SetPixel(x, 0, 255, 0, 0);  // red dot marks the top
    printf("Column %d of %d (counting from the left, starting at 0). Enter = next", x, W - 1); fflush(stdout);
    if (!fgets(buf, sizeof buf, stdin)) break;
  }
  for (int y = 0; y < H; ++y) {
    m->Clear();
    for (int x = 0; x < W; ++x) m->SetPixel(x, y, 255, 255, 255);
    m->SetPixel(0, y, 0, 0, 255);  // blue dot marks the left end
    printf("Row %d of %d (counting from the top, starting at 0). Enter = next", y, H - 1); fflush(stdout);
    if (!fgets(buf, sizeof buf, stdin)) break;
  }
  m->Clear(); delete m; return 0;
}
```

#### 2. Audio device

What name does the USB audio adapter have in `aplay -l` on the Pi? The player's example still points at the 3.5 mm jack (`CARD=Headphones`), which no longer exists now that onboard audio is off.

**Answer:** The USB adapter is `card 2: Audio [AB13X USB Audio]`. Use the name, not the number, because card numbers can change between boots: `CARD=Audio`, ALSA device `plughw:CARD=Audio,DEV=0`. Cards 0 and 1 are the two HDMI outputs (`vc4hdmi0`, `vc4hdmi1`); sound must not go there.

**Update (2026-12-06):** `plughw:CARD=Audio,DEV=0` lets only one mpv play at a time (a second one fails with "Device or resource busy"), which breaks loops under voice lines. The deploy script now uses the USB adapter's PipeWire sink.

**Update (2026-12-07):** The adapter is now an Apple USB-C to 3.5 mm adapter (`card 2: A`); `scripts/run_show.sh` names its PipeWire sink. Through PipeWire the start of every clip was cut off: WirePlumber suspends an output 5 s after its last stream closes, and mpv's `--audio-stream-silence` keeps no stream open through PipeWire. `scripts/wireplumber/51-usb-audio-no-suspend.conf` turns suspend off for USB outputs; `run_show.sh` installs it.

Full `aplay -l` output:

```
card 0: vc4hdmi0 [vc4-hdmi-0], device 0: MAI PCM i2s-hifi-0 [MAI PCM i2s-hifi-0]
card 1: vc4hdmi1 [vc4-hdmi-1], device 0: MAI PCM i2s-hifi-0 [MAI PCM i2s-hifi-0]
card 2: Audio [AB13X USB Audio], device 0: USB Audio [USB Audio]
```

#### 3. Camera

Which model, and is it connected by CSI or USB? The script needs three states: someone nearby, someone at the machine, and someone walking away. Does the camera have to judge distance, or only whether a person is there?

**Answer:** USB camera, "HD USB Camera" (USB ID `32e4:8830`), plugged straight into a Pi USB-A port. It does not work through the hub on the USB-C port, which is not in host mode. Video device: `/dev/video0` (`/dev/video1` is its metadata node, not a second camera). Prefer the stable path `/dev/v4l/by-id/...` in config, because `videoN` numbers can change.

Distance or presence only: both. The camera should see whether a person is there and estimate their distance. (An estimate from one ordinary camera, for example from how big the person appears, not a measured depth.)

Test photo (2026-12-05): the camera captures 1600x1200 MJPEG at 10 fps. It has a wide-angle lens, and in the test it pointed at the ceiling. When mounted, it should face outward, roughly level, at about chest height, toward where visitors approach.

#### 4. Hall sensors: part

Are they bare 3-pin sensors or modules on a small board? A module with its own pull-up to 5 V would put 5 V on Teensy pins 20 and 21.

**Answer:**

#### 5. Hall sensors: readings

For each lever, does the sensor read 1 (magnet seen) or 0 when the lever is in place? How does the reading change while the lever is being pulled?

**Answer:**

#### 6. Lever numbering

Is Lever 1 the small left lever (falls off, held by the electromagnet) and Lever 2 the big right lever (with the punch)?

**Answer:**

#### 7. Switched loads (safety)

Which MOSFETs are used, and do they switch fully on with a 3.3 V gate? Do the electromagnet and the solenoid have flyback diodes?

**Answer:** Electromagnet: IRLB8721 MOSFET (logic level, fully on at 3.3 V for the magnet's current) with a 1N4004 flyback diode (2026-12-07). The magnet's PWM runs at 20 kHz (`MAGNET_PWM_HZ`) so it is silent. The 1N4004 recovers slowly, which heats the MOSFET at that frequency: if it runs hot, use a UF4004 or a Schottky diode, or lower the frequency. Solenoid: not confirmed yet.

### How script actions map to hardware

#### 8. The Punch

The script says to "release whatever mechanism is preventing the lever from being pulled and the punching arm to come out".

- Is that mechanism the punch actuator (ACT 0), or another device that is not wired yet?
- Does the code fire the punch when it sees the big lever pulled (hall 1), or is the punch mechanical?

**Answer:**

#### 9. Hand actuator (ACT 1), Armed Button

- Does a positive speed extend or retract it?
- About how many seconds does a full stroke take at the planned speed?
- For "move to fully press the green button", should it run until BTN 6 reads pressed and then stop?

**Answer:**

#### 10. Dollar eater

- Which motor direction pulls the bill in, and for how many seconds?
- After REJECTED, should the motor reverse to give the bill back?
- "Light up the dollar eater" has no output. Use part of the strip, or skip it?

**Answer:**

#### 11. Reset between shows

Before returning to Intro, how long should each actuator retract? Does someone reattach the lever and refill the marbles by hand?

**Answer:**

### Decisions

#### 12. Countdown

What happens when it reaches 0? Should it stop when Sliders announces "Self Destruct Sequence Cancelled"? For now `matrix_node` stays at "0:00".

**Answer:**

#### 13. Matrix colours and scroll speed

The script sets REJECTED in red and "STATUS :(" in blue. Which colours for the countdown and "STATUS GOOD"? How fast should the text scroll? For now: red unless a command sets a colour (`default_color`), and 20 pixels per second (`scroll_speed`).

**Answer:**

#### 14. Reconciliation

The earlier draft of this scene (and the brain's keypad handling) was removed, so nothing reads the keypad now. Should it be written again?

The script also disagrees with itself: it gives a 1 s grace period after each digit in one place and 2 s after the last key in another. Which wait ends the number?

**Answer:**

#### 15. Recordings

Where are the files on the Pi, and how are they named? The player needs a list of clip IDs and file paths, like `src/fun_hardware/config/clips_test.yaml`. Is there a recording for "zero"? The list in the script starts at 1.

**Answer:**

## Small fixes found (no question needed)

- `diagram_deviations.md` says `Final_Pi_Wiring.png` shows a 4x3 keypad, but that image has no keypad. It does not mention `Teensy_Final_Wiring_Visual.png`, which still shows the 4x3 keypad and button LEDs on pin 34. It also has a typo, "created:w".
- `Final_Teensy_Wiring.png` also still shows the 4x3 keypad and button NeoPixels on pin 34.
- `tools/pi_button_leds/pi_button_leds.py` still defaults to `D18` and its header says GPIO18. Its alternate pins `D18` and `D10` may collide with the matrix.
- The comment at `src/fun_core/src/brain.cpp:17` says `num_leds` must match `teensy_node`. It should say `button_led_node`.
- `docs/progress/Nov11` and `Nov16` describe old hardware: TLC5947 LEDs, a distance sensor on pin 17, and the folders `firmware/teensy_test/` and `firmware/dollar_eater/WIRING.md`, which no longer exist.
- The brain and launch file still use the removed distance sensor (`/teensy/prox_0`, `num_prox`, `prox_sensor`). On real hardware nothing publishes it, so Intro never starts.
