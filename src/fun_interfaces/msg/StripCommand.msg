# What the whole led strip should do. To turn off do: 1 0 0 0
# We might need to expand this later

# Possible values for `mode`
uint8 MODE_SOLID=0   # every LED at the colour
uint8 MODE_CHASE=1   # marquee in the colour

uint8 mode
uint8 r   # 0..255
uint8 g
uint8 b
