#pragma once
#include <Arduino.h>

// Pins and settings. This is the only text file with pin numbers.

// The index into each array is the device ID on the wire.
// Reordering an array changes the wire IDs. Add new devices at the end.

// INPUTS

// BTN IDs 0..7
// Each switch connects its pin to GND when pressed.
// Yes is on pin 3 and No on pin 2 (the wiring diagram has them the other way round).
const uint8_t BTN_PINS[] = { 3, 2, 4, 5, 12, 17, 18, 19 };
const uint8_t NUM_BTNS   = sizeof(BTN_PINS) / sizeof(BTN_PINS[0]);

// HALL IDs 0..1: 0 = Lever 1 (big right lever, punch), 1 = Lever 2 (falls off, held by the magnet).
// Reads 1 while the lever is in place.
const uint8_t HALL_PINS[] = { 20, 21 };
const uint8_t NUM_HALLS   = sizeof(HALL_PINS) / sizeof(HALL_PINS[0]);

// 4x4 keypad. Rows are read, columns are driven.
const uint8_t KEY_ROW_PINS[] = { 26, 27, 28, 29 };
const uint8_t KEY_COL_PINS[] = { 30, 31, 32, 35 };
const uint8_t NUM_KEY_ROWS   = sizeof(KEY_ROW_PINS) / sizeof(KEY_ROW_PINS[0]);
const uint8_t NUM_KEY_COLS   = sizeof(KEY_COL_PINS) / sizeof(KEY_COL_PINS[0]);
const char KEY_CHARS[NUM_KEY_ROWS][NUM_KEY_COLS + 1] = { "123a", "456b", "789c", "0fed" };

// Ship/shore switch (bonus input): 3 positions, ship / off / shore.
// The switch's common is 3.3 V (never 5 V: Teensy 4.1 pins are not 5 V tolerant). In "ship" it
// connects SHIP_PIN to 3.3 V, in "shore" SHORE_PIN; in "off" neither. The internal pull-downs
// keep a pin that is not connected LOW. Both HIGH at once is a wiring fault and reads as off.
const uint8_t SHIP_PIN  = 36;
const uint8_t SHORE_PIN = 37;

// Sliders
const uint8_t SLIDER_PINS[] = { A0, A1, A2 };
const uint8_t NUM_SLIDERS   = sizeof(SLIDER_PINS) / sizeof(SLIDER_PINS[0]);

const uint16_t DEBOUNCE_MS        = 20;
const int      SLIDER_DEADBAND    = 8;   // out of 0..1023
const uint16_t SLIDER_INTERVAL_MS = 20;





// OUTPUTS

const uint8_t DOLLAR_IN1 = 6;   // DRV8871
const uint8_t DOLLAR_IN2 = 7;
const uint8_t PUNCH_RPWM = 8;   // BTS7960 #1. Both actuators: positive speed = forward, ~6 s full stroke, soft stops at both ends
const uint8_t PUNCH_LPWM = 9;
const uint8_t HAND_RPWM  = 10;  // BTS7960 #2
const uint8_t HAND_LPWM  = 11;




// LAMP IDs 0..1
const uint8_t LAMP_PINS[] = { 22, 23 };
const uint8_t NUM_LAMPS   = sizeof(LAMP_PINS) / sizeof(LAMP_PINS[0]);

const uint8_t MAGNET_PIN   = 24;  // MOSFET gate, Lever 2 magnet. On from boot until MAGNET 0 or STOP
const uint8_t SOLENOID_PIN = 25;  // MOSFET gate

// Magnet power. While on, the magnet runs at full power ("grab") when:
//   - the lever is not detected (HALL MAGNET_HALL_ID = 0), except during MAGNET_PULL_GRACE_MS
//     after the lever leaves (the pull / fall-off), and for at most MAGNET_ABSENT_MAX_MS at a time
//   - for MAGNET_GRAB_MS after the lever is detected again, or after the magnet turns on from off
//     with the lever in place, to pull it in all the way
// Otherwise it runs at the hold level (MAGNET <level>), so the coil stays cool.
// Coil heat goes roughly with the level squared.
const uint8_t  MAGNET_BOOT_LEVEL     = 102;    // hold level at boot (0..255, 102 = 40%), until MAGNET <level>
const uint16_t MAGNET_GRAB_MS        = 1000;
const uint16_t MAGNET_PULL_GRACE_MS  = 3000;
const uint32_t MAGNET_ABSENT_MAX_MS  = 60000;  // heat limit: back to the hold level after this
const uint8_t  MAGNET_HALL_ID        = 1;      // HALL ID of the lever the magnet holds
// 20 kHz is above hearing, so the coil does not whine. The flyback diode is a 1N4004 (slow
// recovery): its reverse recovery heats the MOSFET on every PWM cycle, more at higher frequency.
// If the MOSFET runs hot, swap in a fast diode (UF4004, or a Schottky such as 1N5819/SB540),
// or lower this (1000 is gentle on the MOSFET but audible).
const uint32_t MAGNET_PWM_HZ         = 20000;




// The button NeoPixels are not on the Teensy. The Pi drives them from GPIO21 (button_led_node).




// WS2812B strip.
const uint8_t  STRIP_PIN = 33;
const uint16_t STRIP_LEN = 212;
const uint8_t  STRIP_BRIGHTNESS = 255;  // 0..255
const uint8_t  CHASE_GROUP   = 8;       // LEDs on, then the same number off
const uint16_t CHASE_STEP_MS = 100;     // default step; STRIP CHASE can give its own




// SAFETY

const uint32_t MAX_RUN_MS      = 10000;  // motor and actuators
const uint32_t MAX_SOLENOID_MS = 500;
