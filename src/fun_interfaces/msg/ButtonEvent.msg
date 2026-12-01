# A button, switch or hall sensor reported its state (already debounced).
# Sent when the state changes, and again in reply to a snapshot, not continuously.
# Which input it is comes from the topic name, e.g. /teensy/btn_0 or /teensy/hall_1.

builtin_interfaces/Time stamp   # when the change happened
bool pressed                    # buttons: true = pressed; halls: true = sees its magnet
