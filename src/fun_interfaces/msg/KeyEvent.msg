# A keypad key changed state (already debounced). All keys use the same topic: /teensy/key.

builtin_interfaces/Time stamp   # when the change happened
string key                      # "0".."9", "*" or "#"
bool pressed                    # true = pressed down, false = released
