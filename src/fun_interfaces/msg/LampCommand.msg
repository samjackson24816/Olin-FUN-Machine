# What one lamp should do. Which lamp comes from the topic name, e.g. /teensy/lamp_0.
# The lamp keeps doing this until the next command. to turn off: value 0 with period_ms 0

uint8 value        # brightness 0..255
uint16 period_ms   # 0 = steady; 100..60000 = breathe from off to value and back, once per period
