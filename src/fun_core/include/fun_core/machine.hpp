#pragma once
// Machine object is the scene's way to control the physical machine.
// Sends outputs through Hardware, which the brain implements with ROS.

// Scenes get a reference to a machine object that they can use to make changes

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "fun_core/hardware.hpp"
#include "fun_core/ids.hpp"
#include "fun_core/scene.hpp"

namespace fun_core
{

struct MachineConfig
{
  int num_buttons = btn::COUNT;
  int num_sliders = slider::COUNT;
  int num_halls = hall::COUNT;
  int num_motors = motor::COUNT;
  int num_actuators = actuator::COUNT;
  int num_lamps = lamp::COUNT;

  // button_leds[i] = the button that LED i (on button_led_node) sits in.
  // Scenes address LEDs by button
  std::vector<int> button_leds = {btn::YES, btn::BLUE, btn::NO, btn::SPARE};  // as wired (checked)
  std::string fail_scene = "fail";  // where the show goes when the countdown reaches 0
  // Outside punch_scene the punch actuator always pulls back at this speed (its limit switch
  // stops it once it is in), so a punch that got stuck out goes back in. 0 = off.
  int punch_hold_speed = 255;
  std::string punch_scene = "punch";

  // Background music (Machine::music). Volumes are mpv volumes (0..1, cubic: 0.5 = -18 dB).
  float music_volume = 1.0f;       // full level of every music loop
  double music_duck_db = 10.0;     // how far a ducked loop goes down while he talks
  double music_duck_sec = 0.15;    // the fade down when a line starts
  double music_unduck_sec = 0.3;   // the fade back up
  double music_duck_hold_sec = 0.5;  // stays down this long after a line ends (back-to-back lines)
  double music_fade_in_sec = 1.0;
  double music_fade_out_sec = 0.4;  // at a scene change
  // Ship/shore switch (see Machine::ship_shore_input): the tone each side loops, and how loud.
  // Their own clip IDs, so nothing else (a scene, or ducking for the voice) ever touches them.
  std::string ship_tone_clip = "ship_tone";
  std::string shore_tone_clip = "shore_tone";
  float ship_shore_volume = 1.0f;  // full volume, on top of everything else
};

class Machine
{

public:

  using SceneFactory = std::function<std::unique_ptr<Scene>(Machine &)>;

  Machine(Hardware & hardware, MachineConfig config, unsigned seed);
  ~Machine();
  Machine(const Machine &) = delete;
  Machine & operator=(const Machine &) = delete;

  // BRAIN STUFF

  void add_scene(const std::string & name, SceneFactory make);
  bool has_scene(const std::string & name) const;
  void tick();  // every 20 ms

  void button_input(int id, bool pressed);
  void slider_input(int id, int value);
  void hall_input(int id, bool sees_magnet);
  void key_input(char key, bool pressed);
  void presence_input(int level);
  void run_done_input(const std::string & kind, int id);
  // SHIP/SHORE SWITCH (ship_shore::*): global, not part of any scene, so scenes never see it.
  // SHIP loops cfg.ship_tone_clip, SHORE loops cfg.shore_tone_clip, OFF stops the tone. A new
  // position swaps the tone at once. It keeps going through scene changes until the switch goes
  // OFF, and it is sent again every few seconds while on, so a sound player that (re)starts
  // later, or a loop that died, still plays it.
  void ship_shore_input(int state);
  int ship_shore() const {return ship_shore_;}

  // Name of the scene running now ("" before the first one). An unknown name stays here,
  // with no scene running.
  const std::string & scene_name() const {return scene_name_;}

  // SCENE STUFF

  double now() {return hw_.now_sec();}
  std::mt19937 & rng() {return rng_;}
  rclcpp::Logger logger() {return hw_.logger();}

  // SCENE FLOW
  // Leave this scene and start `scene` on the next tick. The last call before then wins.
  void go_to(const std::string & scene);

  // Run fn once, `sec` seconds from now. Returns an ID for cancel(). Timers end with the scene.
  int after(double sec, std::function<void()> fn);
  void cancel(int timer_id);

  // CLIPS
  // Play a clip; it replaces the one playing now. on_done runs (on a later tick) when it ends
  // by itself or fails. It does not run if the clip is replaced, stopped, or the scene changes.
  void play(const std::string & clip_id, std::function<void()> on_done = nullptr, bool loop = false);
  void stop_clip();      // stop the clip playing now; its on_done does not run
  bool line_playing() const {return line_playing_;}  // a non-looping clip is playing
  // Looping sound with a live volume, on top of the clip. volume 0 = stop.
  void sound_loop(const std::string & clip_id, float volume);
  // One-shot sound effect on top of the clip (the clip keeps playing). A new one cuts off the
  // one still playing. Takes are picked at random, never the same one twice in a row.
  void sound_effect(const std::string & clip_id);

  // BACKGROUND MUSIC
  // A looping sound (a /audio/loop, its own mpv) under everything, with fades:
  //   - music() fades it in (music_fade_in_sec). Calling it again for the music playing now
  //     changes nothing; another clip fades the old one out while the new one fades in.
  //   - duck = true: while a line plays (play() without loop), it fades down by music_duck_db
  //     but keeps playing, and comes back up music_duck_hold_sec after the last line ends, so
  //     lines played back to back (the number words) hold it down the whole time.
  //   - volume scales cfg.music_volume for this loop (e.g. 0.825 = -5 dB, mpv's cubic volume),
  //     for music that sits low under everything. Calling music() again with another volume
  //     fades to it.
  //   - music_stop() fades it out (fade_sec, 0 = cut now); a fade-out ends with volume 0,
  //     which stops the loop's mpv.
  // It ends with its scene (a fade-out at the switch) unless the next scene's enter() calls
  // music() or keep_music().
  void music(const std::string & clip_id, bool duck = true, float volume = 1.0f);
  void music_stop(double fade_sec);
  void music_stop() {music_stop(cfg_.music_fade_out_sec);}
  void keep_music() {music_kept_ = true;}
  bool music_playing() const;  // a music loop is on and not fading out

  // LEVER OFF (the small lever, hall::DROP_LEVER, has just been dropped by cutting the magnet)
  // Call it at the moment of the cut. Then, carried on across scene changes by the Machine:
  //   1. sparks_after_sec later (the fall-off sound is over): the sparks clip loops.
  //   2. watch_after_sec after that: it starts looking for the lever to be put back. If the
  //      sensor already sees it then, that counts as put back at once.
  //   3. Put back (the sensor sees it): the sparks stop, the magnet goes to FULL for the rest of
  //      the scene running then, the reattached sound effect plays ("" = none), and that
  //      scene's on_lever_back() runs.
  // It carries on into the next scene only if that scene's enter() calls keep_lever_off(); any
  // other scene change ends it (sparks off), so it never drones on.
  struct LeverOff
  {
    std::string sparks_clip;
    std::string reattached_clip;
    double sparks_after_sec = 0.0;
    double watch_after_sec = 0.0;
  };
  void lever_off(const LeverOff & lever_off);
  void keep_lever_off() {lever_off_kept_ = true;}
  bool lever_off_active() const {return lever_off_phase_ != LeverOffPhase::NONE;}

  // LIGHTS
  void button_led(int button, int r, int g, int b);  // the LED inside btn::*; 0 0 0 = off
  void button_leds_off();
  void lamp(int id, int value, int period_ms = 0);   // lamp::*; period_ms > 0 = pulse
  void strip(int r, int g, int b, StripMode mode = StripMode::SOLID, int chase_step_ms = 0);
  // LEDs first..last (inclusive, 0-based) to one colour, every other LED off. A last past the
  // end of the strip means "to the end".
  void strip_range(int first, int last, int r, int g, int b);

  // LED MATRIX
  // Text wider than the panel: matrix_text scrolls it; matrix_text_fit shows it all at once
  // (wrapped onto two lines and in a smaller font as needed; "\n" forces a new line);
  // matrix_text_typing shows only the end, so each new character pushes the others along.
  void matrix_text(const std::string & text, int r = 0, int g = 0, int b = 0);  // 0 0 0 = red
  void matrix_text_fit(const std::string & text, int r = 0, int g = 0, int b = 0);
  void matrix_text_typing(const std::string & text, int r = 0, int g = 0, int b = 0);
  // Full-height bars at the left and/or right edge of the matrix (nothing else shown).
  void matrix_bars(bool left, bool right, int r = 255, int g = 255, int b = 255);
  // Any pixels: one picture, or an animation that matrix_node loops by itself until the next
  // matrix command. Draw them as text with pixel_grid() (pixel_art.hpp); ready-made ones are in
  // matrix_art.hpp, e.g. m_.matrix_pixels(keypad_waiting()).
  void matrix_pixels(const PixelGrid & grid);
  void matrix_off();

  // SCREEN TEXT
  // Caption-style text on the HDMI screen (white, dark outline, bottom centre), on top of
  // whatever clip plays; it stays up through clip changes. Use it for pointers like "Sliders".
  // "\n" starts a new line. It goes away when the scene changes (see SCENE START).
  void screen_text(const std::string & text);
  void screen_text_clear() {screen_text("");}

  // SCENE START
  // When a scene starts, the strip, each lamp, the matrix and the screen text go off unless
  // enter() sets them (see scene.hpp). Call these in enter() to keep what the last scene left.
  void keep_strip() {strip_set_ = true;}
  void keep_lamp(int id);
  void keep_matrix() {matrix_set_ = true;}
  void keep_screen_text() {screen_text_set_ = true;}

  // GLOBAL COUNTDOWN
  // It keeps counting past 0 into negative time. When it reaches 0 while running, the show
  // goes to config.fail_scene (if that scene exists).
  void countdown_start(double seconds);  // also shows it on the matrix
  void countdown_halve();                // also shows it
  void countdown_set(double seconds);    // set the time left (keeps running); also shows it
  void countdown_show();                 // show it again (e.g. after "REJECTED")
  void countdown_stop();                 // freeze it; the matrix is not changed
  void countdown_clear();                // no countdown at all (new show)
  bool countdown_running() const {return countdown_end_ >= 0.0;}
  double countdown_remaining();          // seconds (negative past 0); frozen value once stopped; 0 if none

  // MOTION
  // Every scene starts with the magnet at REST unless its enter() sets it (or keep_magnet()).
  void magnet(MagnetPower power);
  void keep_magnet() {magnet_set_ = true;}
  void motor(int id, int speed, int ms);
  void actuator(int id, int speed, int ms);
  void solenoid(int ms);
  void stop_motion();  // motor and actuators off (not the magnet, not the solenoid)

  // LATEST INPUTS
  std::optional<bool> button(int id) const;
  std::optional<bool> hall(int id) const;
  int slider(int id) const;  // -1 = unknown
  int presence() const {return presence_;}
  void request_snapshot();

private:
  void switch_scene();
  void run_ready();  // finished clips, then due timers
  void hold_punch_back();  // outside punch_scene: keep the punch actuator pulling back
  void ship_shore_keep_playing();  // send the ship/shore tone again, when it is due
  const std::string & ship_shore_clip(int state) const;  // "" for OFF
  void presence_detection(bool on);  // tell the hardware, if it changed
  void lights_off_unless_set();  // after enter(): see scene.hpp
  void lever_off_step();  // the next step of lever_off(), once its time has come
  void lever_off_end();   // sparks off, nothing more to do
  void lever_back();      // step 3
  void music_step();      // ducking and fades, every tick
  bool accepting() const {return scene_ && pending_scene_.empty();}

  struct Timer
  {
    double due;
    std::function<void()> fn;
  };


  Hardware & hw_;
  MachineConfig cfg_;

  // Constructing

  std::mt19937 rng_;
  std::map<std::string, SceneFactory> factories_;


  std::unique_ptr<Scene> scene_;
  std::string scene_name_;
  std::string pending_scene_;
  int generation_ = 0;  // goes up on every scene change
  int clip_token_ = 0;  // goes up on every play() and stop_clip()
  bool line_playing_ = false;
  std::vector<std::function<void()>> posted_;
  std::map<int, Timer> timers_;
  int next_timer_id_ = 1;
  double punch_hold_next_ = 0.0;  // now() when the pull-back run is sent again
  int ship_shore_ = ship_shore::OFF;
  double ship_shore_next_ = 0.0;  // now() when the tone is sent again (while not OFF)


  double countdown_end_ = -1.0;     // >= 0: running, ends at this now()
  double countdown_frozen_ = 0.0;   // remaining seconds once stopped
  bool countdown_zero_reported_ = false;  // it has passed 0 (logged, fail_scene tried)


  std::vector<std::optional<bool>> buttons_;
  std::vector<std::optional<bool>> halls_;
  std::vector<int> sliders_;
  int presence_ = presence::NOBODY;
  std::optional<bool> detecting_;  // what presence_detection() last told the hardware

  // Set by the scene since the switch began (or kept): lights_off_unless_set() leaves them.
  bool strip_set_ = false;
  bool matrix_set_ = false;
  bool screen_text_set_ = false;
  std::vector<bool> lamp_set_;
  // What the screen shows now, so a repeat or a clear of nothing is not sent.
  // nullopt = not known (before the first scene): the first scene start clears it, in case
  // clip_player still shows text from an earlier brain.
  std::optional<std::string> screen_text_;

  // The magnet: what it was last set to (nullopt = not known yet) and whether the scene starting
  // now set or kept it.
  std::optional<MagnetPower> magnet_;
  bool magnet_set_ = false;

  // lever_off(): where it is, the next step's time, and whether the scene starting now keeps it.
  enum class LeverOffPhase {NONE, FALLING, SPARKS, WATCHING};
  LeverOffPhase lever_off_phase_ = LeverOffPhase::NONE;
  LeverOff lever_off_;
  double lever_off_next_ = 0.0;
  bool lever_off_kept_ = false;

  // music(): each loop playing or fading out (at most two: one fading in, one fading out).
  struct MusicTrack
  {
    std::string clip;
    bool duck = true;
    float volume = 1.0f;    // times cfg.music_volume
    bool fading_in = true;  // the next fade is the fade-in
    bool stopping = false;  // fading out; volume 0 when the fade is over
    // The fade under way: from -> to over [start, start + sec]
    float from = 0.0f;
    float to = 0.0f;
    double start = 0.0;
    double sec = 0.0;
    float sent = -1.0f;  // the last volume sent
    double sent_at = 0.0;
  };
  static float music_level(const MusicTrack & track, double t);  // its volume at t, on its fade
  void music_fade(MusicTrack & track, float to, double sec);
  std::vector<MusicTrack> music_;
  bool music_kept_ = false;
  double duck_until_ = -1.0;  // ducked until then (a line is playing, or just ended)
};

}  // namespace fun_core
