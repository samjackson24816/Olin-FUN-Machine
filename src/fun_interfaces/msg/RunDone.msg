# A timed run ended by itself (topic /teensy/done).
# A run that is stopped or replaced does not send this.

builtin_interfaces/Time stamp   # when the message arrived
string kind                     # "MOTOR", "ACT" or "SOLENOID"
uint8 id
