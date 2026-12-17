# What the LED matrix should show (matrix_node). It keeps showing it until the next command.

# Possible values for `mode`
uint8 MODE_OFF=0
uint8 MODE_COUNTDOWN=1   # count down until countdown_end
uint8 MODE_TEXT=2        # show `text`, e.g. "REJECTED"
uint8 MODE_BARS=3        # full-height bars at the left and/or right edge (bar_left, bar_right)
uint8 MODE_PIXELS=4      # any picture, or an animation that loops: pixels_width x pixels_height
                         # frames in `pixels`, centred on the panel (r g b below are not used)

# Possible values for `layout` (MODE_TEXT only): what to do with text wider than the panel.
# Text that fits on one line in the big font looks the same in every layout.
uint8 LAYOUT_SCROLL=0    # scroll from right to left, over and over (the default)
uint8 LAYOUT_FIT=1       # show it all at once: wrap onto more lines and use a smaller font
                         # as needed. A newline character in `text` forces a new line. Text too
                         # long to fit even in the smallest font scrolls instead.
uint8 LAYOUT_TAIL=2      # for typing: keep the end in view. Characters that no longer fit
                         # drop off the left, so each new one pushes the others along.

uint8 mode
uint8 layout                             # used when mode == MODE_TEXT
string text                              # used when mode == MODE_TEXT
builtin_interfaces/Time countdown_end    # used when mode == MODE_COUNTDOWN
bool bar_left                            # used when mode == MODE_BARS
bool bar_right                           # used when mode == MODE_BARS

# MODE_PIXELS: 3 bytes (r g b) per pixel, row by row from the top left, then the next frame.
# So pixels has pixels_width * pixels_height * 3 * (number of frames) bytes. One frame is a still
# picture; with more, each shows for frame_sec and the last one is followed by the first again.
# A grid smaller than the panel is centred; a bigger one is cut off at the edges.
uint16 pixels_width
uint16 pixels_height
uint8[] pixels
float32 frame_sec

# Colour of the text, the countdown or the bars, 0..255 each.
# 0 0 0 means "not set": the node then uses its default_color parameter.
uint8 r
uint8 g
uint8 b
