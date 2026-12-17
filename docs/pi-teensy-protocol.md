# Pi/Teensy Serial Protocol

Version: 7 (final wiring; `MAGNET` takes a hold level 0..255; `STRIPRANGE` lights part of the strip; version 7 adds the ship/shore switch, `SHIPSHORE`). teensy_node does not refuse a version 6 Teensy: it logs an error and works, without the ship/shore switch. **This file is the single source of truth** for the Teensy's serial protocol: its messages, commands, device IDs and limits.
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
| Pi side | [../src/fun_hardware/src/teensy_node.cpp](../src/fun_hardware/src/teensy_node.cpp) | ROS bridge for this protocol |

To change a pin, edit `pins.h` and upload the firmware again. The wiring diagrams are images and do not update themselves:
if a wire moves, update them or mark them out of date.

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
| HALL | 0 | Hall sensor, Lever 1 (big right lever, with the punch) |
| HALL | 1 | Hall sensor, Lever 2 (small left lever that falls off, held by the magnet) |
| KEY | `0`-`9` `a`-`f` | 4x4 keypad |
| SLIDER | 0 | Slider 1 |
| SLIDER | 1 | Slider 2 |
| SLIDER | 2 | Slider 3 |
| SHIPSHORE | - | Ship/shore switch, 3 positions (ship / off / shore) |

Switches connect their pin to GND when pressed; the Teensy uses its internal pull-ups.

The ship/shore switch is the exception: its common is **3.3 V** (never 5 V, the Teensy 4.1 pins are not 5 V tolerant). It connects the ship pin or the shore pin to 3.3 V, and the Teensy uses its internal pull-downs, so an open pin reads off. Both pins HIGH at once is a wiring fault and is reported as `OFF`.

There is no distance sensor. The final design detects people with a camera on the Pi, so version 2's `PROX` message is gone.

### Outputs

| Command | ID | Device |
|---|---|---|
| LAMP, LAMPPULSE | 0 | Big red button LED (12 V, through a MOSFET) |
| LAMP, LAMPPULSE | 1 | Start button LED (through a MOSFET) |
| STRIP | - | WS2812B strip, 212 LEDs in software |
| MOTOR | 0 | Dollar eater motor (DRV8871) |
| ACT | 0 | Punch actuator (BTS7960 #1). Positive speed = forward (extend) |
| ACT | 1 | Hand actuator (BTS7960 #2). Positive speed = forward (extend) |
| MAGNET | - | Lever 2 electromagnet (MOSFET) |
| SOLENOID | - | Marble release solenoid (MOSFET) |

The wiring diagram shows about 200 strip LEDs; the real strip has 212, which is what `STRIP_LEN` in `pins.h` uses.

## Teensy to Pi messages

| Message | Example | When | Meaning |
|---|---|---|---|
| `READY 7` | "READY 7" | Once after boot (after waiting up to 2 s for a connection) | Firmware is up; protocol version 7. The magnet is **on** (hold level 102, see [Holding the lever](#holding-the-lever)); all other outputs are off. The Pi should resend any state it wants. |
| `BTN <id> <v>` | "BTN 4 1" | On a debounced change | `v` = 1 pressed, 0 released |
| `HALL <id> <v>` | "HALL 0 1" | On a debounced change | `v` = 1: the pin is pulled LOW (sensor sees its magnet, lever in place); 0: pin is high (lever pulled or removed, magnet more than a few cm away) |
| `KEY <key> <v>` | "KEY 7 1" | On a debounced change | `<key>` is the character on the keypad; `v` = 1 pressed, 0 released |
| `SLIDER <id> <v>` | "SLIDER 2 640" | When the value moves more than 8 since the last report, at most every 20 ms | `v` = 0..1023 |
| `SHIPSHORE <state>` | "SHIPSHORE SHIP" | On a debounced change, and in reply to `SNAPSHOT` | `<state>` = `SHIP`, `SHORE` or `OFF`. Moving from ship to shore passes through `OFF`. On the Pi: `/teensy/ship_shore` (`ShipShore`, transient local) |
| `DONE <kind> <id>` | "DONE MOTOR 0" | When a timed run ends by itself | `DONE MOTOR 0`, `DONE ACT 1`, `DONE SOLENOID 0`. A run that is stopped or replaced sends no `DONE`. |
| `PONG` | "PONG" | In reply to `PING` | Link is alive |
| `OK <command>` | "OK LAMP 0 30" | After every accepted command except `PING` and `SNAPSHOT` | The command line echoed back in uppercase, e.g. `OK STOP`. It means accepted, not finished. |
| `ERR <reason>` | "ERR range" | On a rejected line | `unknown` (no such command), `usage` (wrong number or type of fields), `range` (a value or ID is out of range), `toolong` |

## Pi to Teensy messages

| Message | Example | Effect |
|---|---|---|
| `PING` | "PING" | Teensy replies `PONG` |
| `SNAPSHOT` | "SNAPSHOT" | Teensy reports every `BTN`, then every `HALL`, then every `SLIDER`, then `SHIPSHORE`. Keypad keys are not included. |
| `LAMP <id> <v>` | "LAMP 0 30" | Lamp to a steady brightness, 0..255 |
| `LAMPPULSE <id> <v> <period_ms>` | "LAMPPULSE 0 150 2000" | Lamp breathes from off to brightness `v` and back, until the next `LAMP`/`LAMPPULSE` for that ID. `period_ms` is 100..60000 |
| `STRIP <r> <g> <b>` | "STRIP 0 255 0" | Whole strip to one colour. `STRIP 0 0 0` = off |
| `STRIP CHASE <r> <g> <b> [step_ms]` | "STRIP CHASE 0 255 0", "STRIP CHASE 255 255 255 250" | Marquee: 8 LEDs on, 8 off, moving one LED along the strip every `step_ms` (10..10000, default 100) |
| `STRIPRANGE <first> <last> <r> <g> <b>` | "STRIPRANGE 0 46 0 255 0" | LEDs `first`..`last` (inclusive, 0-based) to one colour, every other LED off. Stops a chase. `first` must be on the strip and `last` at least `first`; a `last` past the end means "to the end" |
| `MOTOR <id> <speed> <ms>` | "MOTOR 0 150 500" | Run the motor. `speed` -255..255 (the sign sets the direction), `ms` 0 or more, capped at 10000. Speed 0 or `ms` 0 stops it. |
| `ACT <id> <speed> <ms>` | "ACT 0 100 200" | Same, for an actuator |
| `MAGNET <level>` | "MAGNET 102" | Electromagnet on, with no time limit, holding at `level` (1..255, 255 = full power). `MAGNET 0` = off. See [Holding the lever](#holding-the-lever) |
| `SOLENOID <ms>` | "SOLENOID 100" | Solenoid on for `ms`, capped at 500. `SOLENOID 0` = off |
| `STOP` | "STOP" | Every output off, **including the magnet**, which releases the lever. Teensy replies `OK STOP` |

A new `MOTOR`, `ACT` or `SOLENOID` command replaces the run in progress and restarts its timer.

### Holding the lever

The magnet turns **on when the Teensy boots** and stays on until it receives `MAGNET 0` or `STOP`. `MAGNET <level>` turns it back on. The Pi does not need to keep sending anything.

Power, to keep the coil cool (PWM on pin 24). While the magnet is on:

- **Grab (full power) while the lever is missing.** Whenever HALL 1 reads 0, the magnet runs at full power so it can catch the lever when it is put back.
  - Except for 3 s after HALL 1 changes to 0 (`MAGNET_PULL_GRACE_MS`). That is the pull and the fall-off: the magnet stays at the hold level so it does not fight the person or snatch the falling lever. If the Pi turns the magnet back on during that time, it also starts at the hold level.
  - At most 60 s at a time (`MAGNET_ABSENT_MAX_MS`), to limit heat. After that it drops to the hold level until the lever comes back or a new `MAGNET` turns it on from off.
- **Grab for 1 s after the lever arrives** (`MAGNET_GRAB_MS`). HALL 1 reads 1 a few cm before the lever is seated, so this pulls it in all the way. The same grab happens when the magnet turns on from off with the lever in place, including at boot.
- **Hold** the rest of the time, at the last `MAGNET` level (102 = 40% at boot, `MAGNET_BOOT_LEVEL`). Coil heat goes roughly with the level squared.
- Changing the level while the magnet is on takes effect right away, with no grab. That way a new level can be tested on a lever that is already held.
- On the Pi, `/teensy/magnet` is `std_msgs/UInt8` (0..255, 0 = off). Every scene starts with the magnet at rest: the brain sends its `magnet_hold_level` parameter (default 102). A scene can set it to full (255, e.g. A Big Problem, and after the lever is put back) or off (0, to drop the lever).

- If the Pi stops, crashes or loses the USB link while the Teensy stays powered, the magnet **stays on**.
- If the Teensy restarts, the magnet turns on again, even if it had been released. The Pi must send `MAGNET 0` again if it should stay off.
- The firmware cannot hold the lever without power, or while the Teensy is resetting or being programmed.
