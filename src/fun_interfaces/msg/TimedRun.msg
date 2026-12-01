# Run a motor or actuator for a limited time; the Teensy stops it by itself.
# Which one comes from the topic name, e.g. /teensy/motor_0 or /teensy/act_1.
# A new command replaces the run in progress.

int16 speed          # -255..255, the sign sets the direction; 0 = stop
uint32 duration_ms   # 0 = stop; the Teensy caps it at 10000
