// See pi-teensy-protocol.md for the protocol implemented here

// Reviewed this file: not sure where some of the code is sourced from but it works

#include <Adafruit_NeoPixel.h>
#include "pins.h"

const uint8_t PROTOCOL_VERSION = 7;
const uint8_t MAX_LINE = 63;
const uint16_t PULSE_UPDATE_MS = 20;



// TYPE DECLERATIONS

struct Input { bool stable; bool lastRaw; uint32_t changedMs; };

struct Analog { float filtered; int sent; uint32_t sentMs; };

// A run that ends by itself. kind and id are used in DONE messages.
struct Run { const char *kind; uint8_t id; bool active; uint32_t startMs; uint32_t lengthMs; };


struct Motor { uint8_t pinA; uint8_t pinB; bool isDrv; Run run; };


struct Switched { uint8_t pin; uint32_t maxMs; Run run; };  // timed on/off output

// periodMs = 0: steady. periodMs > 0: fade from off to value and back.
struct Lamp { uint8_t value; uint16_t periodMs; uint32_t startMs; };



enum StripMode { STRIP_SOLID, STRIP_CHASE };

enum ShipShore { SS_OFF, SS_SHIP, SS_SHORE };  // ship/shore switch position



// INPUTS AND OUTPUTS

Input btns[NUM_BTNS];

Input halls[NUM_HALLS];

Input keys[NUM_KEY_ROWS][NUM_KEY_COLS];

Input shipIn;   // SHIP_PIN reads LOW (switch on ship)
Input shoreIn;  // SHORE_PIN reads LOW (switch on shore)

Analog sliders[NUM_SLIDERS];

Motor dollar = { DOLLAR_IN1, DOLLAR_IN2, true, { "MOTOR", 0, false, 0, 0 } };

Motor actuators[] = {
  { PUNCH_RPWM, PUNCH_LPWM, false, { "ACT", 0, false, 0, 0 } },
  { HAND_RPWM, HAND_LPWM, false, { "ACT", 1, false, 0, 0 } },
};

const uint8_t NUM_ACTUATORS = sizeof(actuators) / sizeof(actuators[0]);

Switched solenoid = { SOLENOID_PIN, MAX_SOLENOID_MS, { "SOLENOID", 0, false, 0, 0 } };

Lamp lamps[NUM_LAMPS];

uint32_t lastPulseMs = 0;


Adafruit_NeoPixel strip(STRIP_LEN, STRIP_PIN, NEO_GRB + NEO_KHZ800);

StripMode stripMode = STRIP_SOLID;

uint32_t chaseColour = 0;
uint16_t chaseStepMs = CHASE_STEP_MS;  // set by each STRIP CHASE
uint16_t stripStep = 0;
uint32_t lastStripMs = 0;

void magnetLeverChanged(bool present);  // defined under MAGNET AND SOLENOID

// INPUT CODE

// Debounce one reading
bool debounce(Input &in, bool raw) {

  if (raw != in.lastRaw) {

    in.lastRaw = raw;
    in.changedMs = millis();

  } else if (raw != in.stable && millis() - in.changedMs >= DEBOUNCE_MS) {
    
    in.stable = raw;
    return true;

  }

  return false;

}

// Start up an input
void initInput(Input &in, bool raw) {

  in = { raw, raw, millis() };

}

void sendButton(uint8_t id) { Serial.printf("BTN %d %d\n", id, btns[id].stable); }

void sendHall(uint8_t id) { Serial.printf("HALL %d %d\n", id, halls[id].stable); }

// Update function for all switches
void updateSwitches() {
  for (uint8_t i = 0; i < NUM_BTNS; i++) {

    if (debounce(btns[i], digitalRead(BTN_PINS[i]) == LOW)) sendButton(i);

  }

  for (uint8_t i = 0; i < NUM_HALLS; i++) {

    if (debounce(halls[i], digitalRead(HALL_PINS[i]) == LOW)) {
      sendHall(i);
      if (i == MAGNET_HALL_ID) magnetLeverChanged(halls[i].stable);
    }

  }
}

// Ship/shore switch: the two pins are debounced like buttons, then reported as one state.
// Moving from ship to shore passes through off, so the Pi may see SHIP, OFF, SHORE.
const char *const SHIP_SHORE_NAMES[] = { "OFF", "SHIP", "SHORE" };
ShipShore shipShoreSent = SS_OFF;  // the state last reported

ShipShore shipShoreState() {
  if (shipIn.stable && !shoreIn.stable) return SS_SHIP;
  if (shoreIn.stable && !shipIn.stable) return SS_SHORE;
  return SS_OFF;  // off, or both HIGH (a wiring fault)
}

void sendShipShore() {
  shipShoreSent = shipShoreState();
  Serial.printf("SHIPSHORE %s\n", SHIP_SHORE_NAMES[shipShoreSent]);
}

void updateShipShore() {
  // | rather than ||, so both pins are always debounced.
  bool changed = debounce(shipIn, digitalRead(SHIP_PIN) == LOW) |
                 debounce(shoreIn, digitalRead(SHORE_PIN) == LOW);
  if (changed && shipShoreState() != shipShoreSent) sendShipShore();
}

// Drive one column LOW at a time and see which rows follow. The other columns stay
// as inputs, so two pressed keys cannot short two outputs together.

void updateKeypad() {
  for (uint8_t c = 0; c < NUM_KEY_COLS; c++) {

    pinMode(KEY_COL_PINS[c], OUTPUT);

    digitalWrite(KEY_COL_PINS[c], LOW);

    delayMicroseconds(5);  // let the lines settle
    for (uint8_t r = 0; r < NUM_KEY_ROWS; r++) {

      if (debounce(keys[r][c], digitalRead(KEY_ROW_PINS[r]) == LOW)) {

        Serial.printf("KEY %c %d\n", KEY_CHARS[r][c], keys[r][c].stable);

      }
    }

    pinMode(KEY_COL_PINS[c], INPUT);
  }
}

// get slider value
int sliderValue(uint8_t id) {

  return (int)(sliders[id].filtered + 0.5f);

}


// send slider to serail
void sendSlider(uint8_t id) {

  sliders[id].sent = sliderValue(id);
  sliders[id].sentMs = millis();
  Serial.printf("SLIDER %d %d\n", id, sliders[id].sent);

}

// Smooth each reading, then report it if it moved past the deadband
// and the last report is old enough.
void updateSliders() {
  for (uint8_t i = 0; i < NUM_SLIDERS; i++) {

    int raw = analogRead(SLIDER_PINS[i]);

    sliders[i].filtered += (raw - sliders[i].filtered) * 0.25f;  // low-pass filter

    if (abs(sliderValue(i) - sliders[i].sent) > SLIDER_DEADBAND &&

        millis() - sliders[i].sentMs >= SLIDER_INTERVAL_MS) {
      sendSlider(i);

    }
  }
}

// Pushes all state to pi
void sendSnapshot() {
  for (uint8_t i = 0; i < NUM_BTNS; i++) sendButton(i);
  for (uint8_t i = 0; i < NUM_HALLS; i++) sendHall(i);
  for (uint8_t i = 0; i < NUM_SLIDERS; i++) sendSlider(i);
  sendShipShore();
}

// TIMED RUNS

// Timed runs exist as a redundensy measure for controling things that get hot or move.
// They're asynchronous routines that start up via a command and finish on their own so they don't rely on more signals from the pi.


void startRun(Run &run, uint32_t ms, uint32_t maxMs) {
  run.active = true;
  run.startMs = millis();
  run.lengthMs = min(ms, maxMs);
}

// True once, when the run's time is up.
bool runExpired(const Run &run) {
  return run.active && millis() - run.startMs >= run.lengthMs;
}


// MOTORS AND ACUTATORS 

// Set a pin to a duty cycle 0..255. 0 and 255 use plain digital LOW/HIGH

void setDuty(uint8_t pin, int duty) {
  if (duty <= 0) {

    pinMode(pin, OUTPUT);
    digitalWrite(pin, LOW);

  } else if (duty >= 255) {

    pinMode(pin, OUTPUT);
    digitalWrite(pin, HIGH);

  } else {

    analogWrite(pin, duty);

  }
}

// speed: -255..255, 0 = brake.
void applySpeed(const Motor &m, int speed) {

  if (m.isDrv) {

    // DRV8871: one input HIGH, PWM the other. Both HIGH gives a brake.
    setDuty(m.pinA, speed >= 0 ? 255 : 255 + speed);
    setDuty(m.pinB, speed >= 0 ? 255 - speed : 255);
  } else {

    // BTS7960: PWM one side, the other LOW. Both LOW gives a brake.
    setDuty(m.pinA, speed >= 0 ? speed : 0);
    setDuty(m.pinB, speed >= 0 ? 0 : -speed);
  }
}

// Stop motor immediately
void stopMotor(Motor &m) {

  applySpeed(m, 0);
  m.run.active = false;

}

void runMotor(Motor &m, int speed, uint32_t ms) {

  if (speed == 0 || ms == 0) {

    stopMotor(m);
    return;
  }

  applySpeed(m, speed);

  startRun(m.run, ms, MAX_RUN_MS);
}

// MAGNET AND SOLINOID

// The magnet has no time limit: it stays on until the next MAGNET 0 or STOP.
// Its power follows the rules next to MAGNET_GRAB_MS in pins.h. updateMagnet() applies them.
uint8_t magnetLevel = 0;        // hold level, 0..255. 0 = off
bool magnetGrabbing = false;    // timed grab (MAGNET_GRAB_MS)
uint32_t magnetGrabStartMs = 0;
bool pullGrace = false;         // the lever just left: do not grab yet
uint32_t leverLeftMs = 0;
bool absentGrabbing = false;    // full power because the lever is missing
bool absentGrabDone = false;    // hit MAGNET_ABSENT_MAX_MS; wait for the lever or a new MAGNET
uint32_t absentGrabStartMs = 0;
int magnetDuty = -1;            // last duty written, so the pin is only written on a change

bool leverPresent() { return halls[MAGNET_HALL_ID].stable; }

void startTimedGrab() {
  magnetGrabbing = true;
  magnetGrabStartMs = millis();
}

void updateMagnet() {
  uint32_t now = millis();

  if (magnetGrabbing && now - magnetGrabStartMs >= MAGNET_GRAB_MS) magnetGrabbing = false;
  if (pullGrace && now - leverLeftMs >= MAGNET_PULL_GRACE_MS) pullGrace = false;

  bool wantAbsent = magnetLevel > 0 && !leverPresent() && !pullGrace && !absentGrabDone;
  if (wantAbsent && !absentGrabbing) {
    absentGrabbing = true;
    absentGrabStartMs = now;
  } else if (!wantAbsent) {
    absentGrabbing = false;
  } else if (now - absentGrabStartMs >= MAGNET_ABSENT_MAX_MS) {
    absentGrabbing = false;
    absentGrabDone = true;
  }

  int duty = magnetLevel == 0 ? 0 : (magnetGrabbing || absentGrabbing) ? 255 : magnetLevel;
  if (duty != magnetDuty) {
    magnetDuty = duty;
    setDuty(MAGNET_PIN, duty);
  }
}

// Called on every debounced change of the magnet's hall sensor.
void magnetLeverChanged(bool present) {
  if (present) {
    pullGrace = false;
    absentGrabDone = false;
    startTimedGrab();  // it is a few cm away: pull it in all the way
  } else {
    pullGrace = true;  // being pulled off or falling: do not fight it
    leverLeftMs = millis();
  }
  updateMagnet();
}

// level 0 = off. Changing the level while on applies right away, with no grab, so a new
// level can be tested on a lever that is already held.
void setMagnet(uint8_t level) {
  bool turningOn = magnetLevel == 0 && level > 0;
  magnetLevel = level;
  if (level == 0) magnetGrabbing = false;
  if (turningOn) {
    absentGrabDone = false;
    if (leverPresent()) startTimedGrab();  // not while it falls: the absent rule handles that
  }
  updateMagnet();
}

void stopSwitched(Switched &s) {
  digitalWrite(s.pin, LOW);
  s.run.active = false;
}

void runSwitched(Switched &s, uint32_t ms) {
  if (ms == 0) {
    stopSwitched(s);
    return;
  }
  digitalWrite(s.pin, HIGH);
  startRun(s.run, ms, s.maxMs);
}

// Switch off everything whose time is up. Runs first in every loop.
void updateRuns() {

  Motor *motors[] = { &dollar, &actuators[0], &actuators[1] };

  for (Motor *m : motors) {

    if (runExpired(m->run)) {

      stopMotor(*m);
      Serial.printf("DONE %s %d\n", m->run.kind, m->run.id);
    }
  }

  if (runExpired(solenoid.run)) {

    stopSwitched(solenoid);
    Serial.printf("DONE %s %d\n", solenoid.run.kind, solenoid.run.id);
  }
}

// BUTTONS AND LAMPS

// 0.0 to 1.0 how bright a lamp is right now, as a fraction of its value.
float lampLevel(const Lamp &lamp) {

  if (lamp.periodMs == 0) return 1.0f;

  float phase = (float)((millis() - lamp.startMs) % lamp.periodMs) / lamp.periodMs;
  float wave = (1.0f - cosf(2.0f * PI * phase)) / 2.0f;  // 0 -> 1 -> 0, smooth
  return wave * wave;  // squared for better eyesight

}

void drawLamp(uint8_t id) {

  analogWrite(LAMP_PINS[id], (int)(lamps[id].value * lampLevel(lamps[id]) + 0.5f));
}


void setLamp(uint8_t id, uint8_t value, uint16_t periodMs) {

  lamps[id] = { value, periodMs, millis() };
  drawLamp(id);
}

void updatePulses() {

  if (millis() - lastPulseMs < PULSE_UPDATE_MS) return;

  lastPulseMs = millis();

  for (uint8_t i = 0; i < NUM_LAMPS; i++) {

    if (lamps[i].periodMs != 0) drawLamp(i);
  }
}



// LED STRIP

void stripFill(uint8_t r, uint8_t g, uint8_t b) {

  stripMode = STRIP_SOLID;
  strip.fill(strip.Color(r, g, b));
  strip.show();
}

// LEDs first..last to one colour, every other LED off.
void stripRange(uint16_t first, uint16_t last, uint8_t r, uint8_t g, uint8_t b) {

  stripMode = STRIP_SOLID;
  strip.clear();
  strip.fill(strip.Color(r, g, b), first, last - first + 1);
  strip.show();
}

void startChase(uint32_t colour, uint16_t stepMs) {

  stripMode = STRIP_CHASE;
  chaseColour = colour;
  chaseStepMs = stepMs;
  stripStep = 0;
  lastStripMs = millis() - 1000;  // draw the first frame right away
}

// Marquee: CHASE_GROUP LEDs on, CHASE_GROUP off, moving toward higher numbers.

void drawChase() {

  const uint16_t cycle = 2 * CHASE_GROUP;

  for (uint16_t i = 0; i < STRIP_LEN; i++) {

    bool on = (i + cycle - stripStep % cycle) % cycle < CHASE_GROUP;
    strip.setPixelColor(i, on ? chaseColour : 0);
  }
}

void updateStrip() {

  if (stripMode == STRIP_SOLID) return;

  if (millis() - lastStripMs < chaseStepMs) return;

  lastStripMs = millis();

  drawChase();

  strip.show();

  stripStep = (stripStep + 1) % (2 * CHASE_GROUP);
}

// TURN OFF TO BE SAFE

void allOff() {
  setMagnet(0);

  stopSwitched(solenoid);

  stopMotor(dollar);

  for (uint8_t i = 0; i < NUM_ACTUATORS; i++) stopMotor(actuators[i]);
  for (uint8_t i = 0; i < NUM_LAMPS; i++) setLamp(i, 0, 0);

  stripFill(0, 0, 0);
}

// COMMAND COMPOSING

// A whole number, optionally negative, of at most 9 digits (so it cannot overflow).
bool parseInt(const char *text, long &value) {

  const char *p = text;

  if (*p == '-') p++;

  size_t digits = strlen(p);

  if (digits == 0 || digits > 9) return false;

  for (; *p; p++) {
    if (!isdigit((unsigned char)*p)) return false;
  }

  value = atol(text);

  return true;
}

// Check bounds
bool inRange(long v, long lo, long hi) { return v >= lo && v <= hi; }

// Check color is valid
bool isColor(const long *c) {
  return inRange(c[0], 0, 255) && inRange(c[1], 0, 255) && inRange(c[2], 0, 255);
}

// Check period is within reasonable bounds
bool isPeriod(long ms) { return inRange(ms, 10, 600000); }




// This is our big command composer function
// It's just built of the protocol pretty rigidly, but that's ok since we won't change the protocol much in the future
const char *runCommand(const char *cmd, char **args, uint8_t argc) {

  if (strcmp(cmd, "STRIP") == 0 && argc >= 1 && strcmp(args[0], "CHASE") == 0) {

    // STRIP CHASE <r> <g> <b> [step_ms]: step_ms is how long each step lasts (default CHASE_STEP_MS)
    long c[3];
    long stepMs = CHASE_STEP_MS;

    if ((argc != 4 && argc != 5) || !parseInt(args[1], c[0]) || !parseInt(args[2], c[1]) ||
        !parseInt(args[3], c[2]) || (argc == 5 && !parseInt(args[4], stepMs))) return "usage";

    if (!isColor(c) || !inRange(stepMs, 10, 10000)) return "range";

    startChase(strip.Color(c[0], c[1], c[2]), (uint16_t)stepMs);

    return nullptr;
  }

  // Every other command takes only numbers. How many does this one need?

  struct Spec { const char *name; uint8_t argc; };

  static const Spec SPECS[] = {
    { "STOP", 0 }, { "STRIP", 3 }, { "STRIPRANGE", 5 }, { "LAMP", 2 },
    { "LAMPPULSE", 3 }, { "MOTOR", 3 }, { "ACT", 3 }, { "MAGNET", 1 }, { "SOLENOID", 1 },
  };

  const Spec *spec = nullptr;

  for (const Spec &s : SPECS) {

    if (strcmp(cmd, s.name) == 0) spec = &s;

  }

  if (spec == nullptr) return "unknown";

  if (argc != spec->argc) return "usage";

  long n[5] = { 0 };

  for (uint8_t i = 0; i < argc; i++) {
    if (!parseInt(args[i], n[i])) return "usage";
  }

  if (strcmp(cmd, "STOP") == 0) {

    allOff();

  } else if (strcmp(cmd, "STRIP") == 0) {

    if (!isColor(n)) return "range";

    stripFill(n[0], n[1], n[2]);

  } else if (strcmp(cmd, "STRIPRANGE") == 0) {

    // A last past the end means "to the end"
    if (!inRange(n[0], 0, STRIP_LEN - 1) || n[1] < n[0] || !isColor(n + 2)) return "range";

    stripRange(n[0], min(n[1], (long)(STRIP_LEN - 1)), n[2], n[3], n[4]);

  } else if (strcmp(cmd, "LAMP") == 0) {

    if (!inRange(n[0], 0, NUM_LAMPS - 1) || !inRange(n[1], 0, 255)) return "range";

    setLamp(n[0], n[1], 0);

  } else if (strcmp(cmd, "LAMPPULSE") == 0) {

    if (!inRange(n[0], 0, NUM_LAMPS - 1) || !inRange(n[1], 0, 255) || !isPeriod(n[2])) {
      return "range";
    }

    setLamp(n[0], n[1], n[2]);

  } else if (strcmp(cmd, "MOTOR") == 0 || strcmp(cmd, "ACT") == 0) {

    bool isAct = strcmp(cmd, "ACT") == 0;

    if (!inRange(n[0], 0, isAct ? NUM_ACTUATORS - 1 : 0) || !inRange(n[1], -255, 255) ||
        n[2] < 0) return "range";
    runMotor(isAct ? actuators[n[0]] : dollar, n[1], n[2]);

  } else if (strcmp(cmd, "MAGNET") == 0) {

    if (!inRange(n[0], 0, 255)) return "range";

    setMagnet(n[0]);

  } else {  // SOLENOID

    if (n[0] < 0) return "range";

    runSwitched(solenoid, n[0]);

  }

  return nullptr;
}

void handleLine(char *line) {

  for (char *p = line; *p; p++) *p = toupper((unsigned char)*p);
  char echo[MAX_LINE + 1];
  strcpy(echo, line);
  char *cmd = strtok(line, " ");
  if (cmd == nullptr) return;

  // No command has more than 5 arguments (STRIPRANGE); a 6th is kept so it can be rejected.
  char *args[6];

  uint8_t argc = 0;

  while (argc < 6) {

    char *token = strtok(nullptr, " ");
    if (token == nullptr) break;
    args[argc++] = token;

  }

  if (argc == 0 && strcmp(cmd, "PING") == 0) {
    Serial.println("PONG");

  } else if (argc == 0 && strcmp(cmd, "SNAPSHOT") == 0) {
    sendSnapshot();

  } else if (strcmp(cmd, "PING") == 0 || strcmp(cmd, "SNAPSHOT") == 0) {
    Serial.println("ERR usage");

  } else {
    const char *error = runCommand(cmd, args, argc);
    if (error) Serial.printf("ERR %s\n", error);
    else Serial.printf("OK %s\n", echo);

  }
}

// This is our big command interpreter function
// Collect characters until \n, then handle the line. Over-long lines are discarded.
void updateSerial() {
  static char buf[MAX_LINE + 1];
  static uint8_t len = 0;
  static bool tooLong = false;

  while (Serial.available() > 0) {
    char c = Serial.read();

    if (c == '\n') {
      if (tooLong) {
        Serial.println("ERR toolong");

      } else if (len > 0) {
        buf[len] = '\0';
        handleLine(buf);

      }
      len = 0;

      tooLong = false;

      return;  // one command per loop, so timed runs are never kept waiting

    } else if (c != '\r') {
      if (len < MAX_LINE) buf[len++] = c;

      else tooLong = true;
    }
  }
}

// ---------- Main ----------

void setup() {
  // First of all hold every MOSFET gate and driver input that could move something.
  const uint8_t lowPins[] = { MAGNET_PIN, SOLENOID_PIN, LAMP_PINS[0], LAMP_PINS[1],
                              PUNCH_RPWM, PUNCH_LPWM, HAND_RPWM, HAND_LPWM };

  for (uint8_t pin : lowPins) {
    digitalWrite(pin, LOW);
    pinMode(pin, OUTPUT);
  }

  analogWriteFrequency(MAGNET_PIN, MAGNET_PWM_HZ);  // pin 24 has its own PWM timer (FlexPWM1_2)

  for (uint8_t pin : BTN_PINS) pinMode(pin, INPUT_PULLUP);
  for (uint8_t pin : HALL_PINS) pinMode(pin, INPUT_PULLUP);
  for (uint8_t pin : KEY_ROW_PINS) pinMode(pin, INPUT_PULLUP);
  for (uint8_t pin : KEY_COL_PINS) pinMode(pin, INPUT);
  pinMode(SHIP_PIN, INPUT_PULLUP);
  pinMode(SHORE_PIN, INPUT_PULLUP);

  strip.begin();
  strip.setBrightness(STRIP_BRIGHTNESS);
  allOff();
  // Read the hall sensors before the magnet turns on, so it knows whether the lever is there.
  for (uint8_t i = 0; i < NUM_HALLS; i++) initInput(halls[i], digitalRead(HALL_PINS[i]) == LOW);
  setMagnet(MAGNET_BOOT_LEVEL);  // lever always on

  Serial.begin(115200);  // Teensy USB serial ignores the baud rate

  uint32_t start = millis();

  while (!Serial && millis() - start < 2000) {
    // wait up to 2 s for the Pi or a serial monitor, so READY is not missed
  }

  // Start from the current states, so nothing is reported at boot.

  for (uint8_t i = 0; i < NUM_BTNS; i++) initInput(btns[i], digitalRead(BTN_PINS[i]) == LOW);
  for (uint8_t i = 0; i < NUM_HALLS; i++) initInput(halls[i], digitalRead(HALL_PINS[i]) == LOW);
  initInput(shipIn, digitalRead(SHIP_PIN) == LOW);
  initInput(shoreIn, digitalRead(SHORE_PIN) == LOW);
  shipShoreSent = shipShoreState();  // the Pi asks with SNAPSHOT after READY
  for (uint8_t i = 0; i < NUM_SLIDERS; i++) {
    sliders[i].filtered = analogRead(SLIDER_PINS[i]);
    sliders[i].sent = sliderValue(i);
    sliders[i].sentMs = millis();
  }

  Serial.printf("READY %d\n", PROTOCOL_VERSION);
}





// LOOP
void loop() {
  updateRuns();
  updateMagnet();
  updateSerial();
  updateSwitches();
  updateShipShore();
  updateKeypad();
  updateSliders();
  updatePulses();
  updateStrip();
}
