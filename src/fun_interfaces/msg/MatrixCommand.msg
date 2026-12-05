# What the LED matrix should show (matrix_node). It keeps showing it until the next command.
# Text that is wider than the panel scrolls from right to left, over and over.

# Possible values for `mode`
uint8 MODE_OFF=0
uint8 MODE_COUNTDOWN=1   # count down until countdown_end
uint8 MODE_TEXT=2        # show `text`, e.g. "REJECTED"

uint8 mode
string text                              # used when mode == MODE_TEXT
builtin_interfaces/Time countdown_end    # used when mode == MODE_COUNTDOWN

# Colour of the text or the countdown, 0..255 each.
# 0 0 0 means "not set": the node then uses its default_color parameter.
uint8 r
uint8 g
uint8 b
