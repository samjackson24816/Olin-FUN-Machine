# The ship/shore switch (bonus input, 3 positions): which side it is on. Already debounced.
# Topic /teensy/ship_shore, transient local (latched): a node that starts later still gets the
# current position. Sent on every change and again in reply to a snapshot.

uint8 OFF = 0
uint8 SHIP = 1
uint8 SHORE = 2

builtin_interfaces/Time stamp   # when the change happened
uint8 state                     # OFF, SHIP or SHORE
