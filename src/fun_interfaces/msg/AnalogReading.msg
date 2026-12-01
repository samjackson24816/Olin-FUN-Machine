# An analog reading. teensy_node uses this for sliders (filtered by the Teensy): sent when
# one moves, and again in reply to a snapshot. Intro's temporary distance input
# (/teensy/prox_0, published by hand) uses it too.
# Which input it is comes from the topic name, e.g. /teensy/slider_0.

builtin_interfaces/Time stamp   # when the reading arrived
uint16 value                    # 0..1023 (for the distance input: bigger = closer)
