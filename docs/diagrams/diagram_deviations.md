


# Deviations from the wiring diagrams

This file contains all the deviations in our system since the diagrams were created.

Where the real wiring differs from `Final_Teensy_Wiring.png` and `Final_Pi_Wiring.png`.
The code (`firmware/teensy/pins.h` and the Pi tools) matches reality. The diagrams are out of date on these points.

# Keypad


| | Diagram | Reality |
|---|---|---|
| Size | 4×3 (`1-9 * 0 #`) | 4×4 (`123a 456b 789c 0fed`) |
| Rows | R1-R4 on pins 26, 27, 28, 29 | Same |
| Columns | C1-C3 on pins 30, 31, 32 | C1-C3 on 30, 31, 32, plus **C4 on Teensy pin 35** |

- One extra column wire, to pin 35.
- The key characters are in `KEY_CHARS` in `pins.h`.
- Changed 2026-12-02 (commit "Added change to 4x4 keypad").

# Ship/shore switch (not on the diagrams)

3-position switch, ship / off / shore. Common to **3.3 V** (not 5 V: Teensy 4.1 pins are not 5 V tolerant).

| Position | Teensy pin |
|---|---|
| Ship | **36** (HIGH in ship) |
| Shore | **37** (HIGH in shore) |

Internal pull-downs, so off reads LOW on both. Added 2026-12-17 (protocol version 7).

# Yes and No buttons

`Final_Teensy_Wiring.png` has the Yes and No switch pins swapped.

| | Diagram | Reality (checked on the hardware, 2026-12-17) |
|---|---|---|
| Pin 2 | Yes | **No** (BTN 1) |
| Pin 3 | No | **Yes** (BTN 0) |

- Pressing Yes used to report No and the other way round. `BTN_PINS` in `pins.h` now matches the real wiring, so the wire IDs (BTN 0 = Yes, BTN 1 = No) did not change.

# Button LEDs


| | Diagram | Reality (checked on the hardware) |
|---|---|---|
| Data line source | Teensy pin 34, through BSS138 ch2 and 330Ω (5 V level shift) | **Raspberry Pi GPIO21** |
| Pi diagram | No GPIO connection to button LEDs (the 13 GPIO wires are for the HUB75 matrix) | One extra GPIO wire, to GPIO21 |

- Test on the Pi: `./run.sh` in `tools/pi_button_leds` (default pin D21) turned the LEDs on.
- Test on the Teensy: `LED 0..3` commands were accepted (`OK LED ...`) but the LEDs did **not** light. Teensy pin 34 is not connected to them.
- The software now matches reality: `button_led_node` on the Pi drives them from GPIO21 (needs root). The Teensy `LED` command and `BTN_LED_PIN` were removed (protocol version 4).
- The LED matrix library must not use the same PWM/PCM hardware at the same time.

# Sliders

The Teensy diagram and the code both have 3 sliders (A0-A2). The older high-level diagram showed 2.

# Levers

`Final_Teensy_Wiring.png` has the two lever labels swapped.

| | Diagram | Reality (checked on the dashboard, 2026-12-05) |
|---|---|---|
| Pin 20, HALL 0 | "Hall sensor, Lever 1", the falling-off lever | **Lever 1 = big right lever, with the punch** |
| Pin 21, HALL 1 | "Hall sensor, Lever 2", the punch lever | **Lever 2 = small left lever that falls off** |
| MOSFET 3 (pin 24) | "Lever 1 electromagnet" | Holds **Lever 2** |
| BTS7960 #1 (pins 8, 9) | "Lever 2 puncher actuator" | Belongs to **Lever 1** |

Both hall sensors read 1 while their lever is in place, and 0 once the magnet is more than a few cm away.
