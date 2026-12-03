# Pi/Teensy Serial Protocol

Version: 3 (final wiring). **This file is the single source of truth** for the Teensy's serial protocol: its messages, commands, device IDs and limits.
**Pin numbers live only in [pins.h](../firmware/teensy/pins.h).**
If the firmware and this file disagree, fix whichever one is wrong in the same change.

## Where everything is

| What | Where | Role |
|---|---|---|
| Protocol, device IDs, limits | this file | The spec |
| Wiring diagram | [diagrams/Final_Teensy_Wiring.png](diagrams/Final_Teensy_Wiring.png) | What is physically connected |
| Pin numbers and firmware settings | [../firmware/teensy/pins.h](../firmware/teensy/pins.h) | The only text source for pin numbers |
| Final Teensy firmware | [../firmware/teensy/teensy.ino](../firmware/teensy/teensy.ino) | Implements this protocol |
| Upload the final firmware | [../scripts/upload_teensy.sh](../scripts/upload_teensy.sh) | Compile, upload, open the serial monitor |
| Pi side | [../src/fun_hardware/src/teensy_node.cpp](../src/fun_hardware/src/teensy_node.cpp) | ROS bridge for this protocol; not yet tested on real hardware |

To change a pin, edit `pins.h` and upload the firmware again. The wiring diagrams are images and do not update themselves:
if a wire moves, update them or mark them out of date.

### Known deviations from the wiring diagrams

| Diagram | Reality (code is correct) | Since |
|---|---|---|
| `Final_Teensy_Wiring.png` / `Final_Pi_Wiring.png` show a 4x3 keypad (`1-9 * 0 #`) on pins 26-29 (rows) and 30-32 (columns) | Now a 4x4 keypad (`123a 456b 789c 0fed`). One extra column wire to **Teensy pin 35** | 2026-12-02 |

## Design rules

- The Teensy only reports inputs and drives outputs. It never decides; the Pi does.
- The Teensy knows IDs only. Names ("start button") live on the Pi.
- Keep transmissions clean: debounce inputs, and send patterns (lamp pulse, strip chase) as one command instead of a stream of updates.
- Motors, actuators and the solenoid are timed runs that switch themselves off. The one exception is the electromagnet.

## Transport

- USB serial (Teensy native USB CDC). The baud setting is ignored; use 115200.
- ASCII text, one message per line, terminated by `\n` (`\r` is ignored).
- Maximum line length: 63 characters. Longer lines are discarded.
- Fields are separated by spaces. Send commands in uppercase (lowercase is accepted for typing by hand).
- Numbers are whole numbers of at most 9 digits (longer ones get `ERR usage`). A command with a missing, extra or non-numeric field is rejected.

## Device IDs

IDs are 0-based, counted separately for each type. Add new devices at the end, so existing IDs do not change.

### Inputs

| Type | ID | Device |
|---|---|---|
| BTN | 0 | Yes button |
| BTN | 1 | No button |
| BTN | 2 | Blue (hand) button |
| BTN | 3 | Spare button |
| BTN | 4 | Big red button |
| BTN | 5 | Start button |
| BTN | 6 | Green button (inside, pressed by the hand actuator) |
| BTN | 7 | Dollar eater limit switch |
| HALL | 0 | Hall sensor, lever 1 |
| HALL | 1 | Hall sensor, lever 2 |
| KEY | `0`-`9` `a`-`f` | 4x4 keypad |
| SLIDER | 0 | Slider 1 |
| SLIDER | 1 | Slider 2 |
| SLIDER | 2 | Slider 3 |

Switches connect their pin to GND when pressed; the Teensy uses its internal pull-ups.

There is no distance sensor. The final design detects people with a camera on the Pi, so version 2's `PROX` message is gone.

### Outputs

| Command | ID | Device |
|---|---|---|
| LED | 0-3 | Button NeoPixels, in chain order: Yes, No, Blue, Spare |
| LAMP, LAMPPULSE | 0 | Big red button LED (12 V, through a MOSFET) |
| LAMP, LAMPPULSE | 1 | Start button LED (through a MOSFET) |
| STRIP | - | WS2812B strip, 212 LEDs in software |
| MOTOR | 0 | Dollar eater motor (DRV8871) |
| ACT | 0 | Punch actuator (BTS7960 #1) |
| ACT | 1 | Hand actuator (BTS7960 #2) |
| MAGNET | - | Lever 1 electromagnet (MOSFET) |
| SOLENOID | - | Marble release solenoid (MOSFET) |

The wiring diagram shows about 200 strip LEDs and the code uses 212. If you count them, update `STRIP_LEN` in `pins.h`.

## Teensy to Pi messages

| Message | Example | When | Meaning |
|---|---|---|---|
| `READY 3` | "READY 3" | Once after boot (after waiting up to 2 s for a connection) | Firmware is up; protocol version 3. The magnet is **on**; all other outputs are off. The Pi should resend any state it wants. |
| `BTN <id> <v>` | "BTN 4 1" | On a debounced change | `v` = 1 pressed, 0 released |
| `HALL <id> <v>` | "HALL 0 1" | On a debounced change | `v` = 1: the pin is pulled LOW (sensor sees its magnet); 0: pin is high |
| `KEY <key> <v>` | "KEY 7 1" | On a debounced change | `<key>` is the character on the keypad; `v` = 1 pressed, 0 released |
| `SLIDER <id> <v>` | "SLIDER 2 640" | When the value moves more than 8 since the last report, at most every 20 ms | `v` = 0..1023 |
| `DONE <kind> <id>` | "DONE MOTOR 0" | When a timed run ends by itself | `DONE MOTOR 0`, `DONE ACT 1`, `DONE SOLENOID 0`. A run that is stopped or replaced sends no `DONE`. |
| `PONG` | "PONG" | In reply to `PING` | Link is alive |
| `OK <command>` | "OK LAMP 0 30" | After every accepted command except `PING` and `SNAPSHOT` | The command line echoed back in uppercase, e.g. `OK STOP`. It means accepted, not finished. |
| `ERR <reason>` | "ERR range" | On a rejected line | `unknown` (no such command), `usage` (wrong number or type of fields), `range` (a value or ID is out of range), `toolong` |

## Pi to Teensy messages

| Message | Example | Effect |
|---|---|---|
| `PING` | "PING" | Teensy replies `PONG` |
| `SNAPSHOT` | "SNAPSHOT" | Teensy reports every `BTN`, then every `HALL`, then every `SLIDER`. Keypad keys are not included. |
| `LED <id> <r> <g> <b>` | "LED 0 0 255 0" | Button NeoPixel to a solid colour, 0..255 each. `0 0 0` = off |
| `LAMP <id> <v>` | "LAMP 0 30" | Lamp to a steady brightness, 0..255 |
| `LAMPPULSE <id> <v> <period_ms>` | "LAMPPULSE 0 150 2000" | Lamp breathes from off to brightness `v` and back, until the next `LAMP`/`LAMPPULSE` for that ID. `period_ms` is 100..60000 |
| `STRIP <r> <g> <b>` | "STRIP 0 255 0" | Whole strip to one colour. `STRIP 0 0 0` = off |
| `STRIP CHASE <r> <g> <b>` | "STRIP CHASE 0 255 0" | Marquee: 2 LEDs on, 2 off, moving along the strip |
| `MOTOR <id> <speed> <ms>` | "MOTOR 0 150 500" | Run the motor. `speed` -255..255 (the sign sets the direction), `ms` 0 or more, capped at 10000. Speed 0 or `ms` 0 stops it. |
| `ACT <id> <speed> <ms>` | "ACT 0 100 200" | Same, for an actuator |
| `MAGNET <v>` | "MAGNET 1" | `MAGNET 1` = electromagnet on, with no time limit. `MAGNET 0` = off |
| `SOLENOID <ms>` | "SOLENOID 100" | Solenoid on for `ms`, capped at 500. `SOLENOID 0` = off |
| `STOP` | "STOP" | Every output off, **including the magnet**, which releases the lever. Teensy replies `OK STOP` |

A new `MOTOR`, `ACT` or `SOLENOID` command replaces the run in progress and restarts its timer.

### Holding the lever

The magnet turns **on when the Teensy boots** and stays on until it receives `MAGNET 0` or `STOP`. `MAGNET 1` turns it back on. The Pi does not need to keep sending anything.

- If the Pi stops, crashes or loses the USB link while the Teensy stays powered, the magnet **stays on**.
- If the Teensy restarts, the magnet turns on again, even if it had been released. The Pi must send `MAGNET 0` again if it should stay off.
- The firmware cannot hold the lever without power, or while the Teensy is resetting or being programmed.
