# What the whole LED strip should do. To turn it off, send MODE_SOLID with RGB all zero.

# Possible values for `mode`
uint8 MODE_SOLID=0   # every LED at the colour
uint8 MODE_CHASE=1   # 8 LEDs on, 8 off, chasing along the strip

uint8 mode
uint8 r   # 0..255
uint8 g
uint8 b

# Only part of the strip (MODE_SOLID only): LEDs first..first+count-1 get the colour and every
# other LED goes off. count 0 (the default) = the whole strip.
uint16 first  # first LED, 0-based
uint16 count  # how many LEDs from `first`

# MODE_CHASE only: ms per step of the chase (10..10000). 0 (the default) = the Teensy's default.
uint16 step_ms
