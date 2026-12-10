"""LED engine for the four button NeoPixels: holds colours, runs animations, owns the hardware.

Used by dashboard_server.py. With sim=True no hardware or libraries are needed (for testing
the dashboard on a Mac). On the Pi, real NeoPixels need root.
"""

import math
import threading
import time

NAMES = ['Yes', 'Blue', 'No', 'Spare']          # LED ids 0..3 in chain order, as on the machine
PINS = ['D21', 'D18', 'D12', 'D13', 'D19', 'D10']  # D10 needs SPI enabled
ORDERS = ['GRB', 'RGB']
MODES = ['static', 'rainbow', 'chase', 'blink', 'breathe', 'test']
TEST_COLORS = [(255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 255)]
OFF = (0, 0, 0)


def wheel(pos):
    pos = int(pos) % 255
    if pos < 85:
        return (255 - pos * 3, pos * 3, 0)
    if pos < 170:
        pos -= 85
        return (0, 255 - pos * 3, pos * 3)
    pos -= 170
    return (pos * 3, 0, 255 - pos * 3)


def scale(color, k):
    return tuple(int(c * k) for c in color)


class SimPixels:
    """Stand-in for neopixel.NeoPixel when there is no hardware."""

    def __init__(self, count):
        self.pixels = [OFF] * count
        self.brightness = 1.0

    def __setitem__(self, i, color):
        self.pixels[i] = tuple(color)

    def fill(self, color):
        self.pixels = [tuple(color)] * len(self.pixels)

    def show(self):
        pass

    def deinit(self):
        pass


class Strip:
    def __init__(self, pin='D21', count=4, brightness=255, order='RGB', sim=False):
        self.lock = threading.RLock()
        self.sim = sim
        self.pin, self.count, self.brightness, self.order = pin, count, brightness, order
        self.colors = [(255, 255, 255)] * count   # the "base" colour of each LED
        self.frame = list(self.colors)            # what is actually shown right now
        self.mode, self.speed = 'static', 5
        self.chase_color = (0, 255, 255)
        self.error = None
        self.px = None
        self._open()
        self.running = True
        threading.Thread(target=self._loop, daemon=True).start()

    # ---- hardware ----
    def _open(self):
        """(Re)open the pixels with the current settings. Raises RuntimeError on failure."""
        with self.lock:
            if self.px is not None:
                try:
                    self.px.fill(OFF)
                    self.px.show()
                    self.px.deinit()
                except Exception:
                    pass
                self.px = None
            if self.sim:
                self.px = SimPixels(self.count)
            else:
                try:
                    import board
                    import neopixel
                    self.px = neopixel.NeoPixel(
                        getattr(board, self.pin), self.count, brightness=self.brightness / 255,
                        auto_write=False, pixel_order=getattr(neopixel, self.order))
                except Exception as e:  # missing libs, not root, bad pin...
                    raise RuntimeError(f'cannot open {self.pin}: {e}') from e
            self.colors = (self.colors + [(255, 255, 255)] * self.count)[:self.count]
            self.frame = (self.frame + [OFF] * self.count)[:self.count]
            self.error = None

    def configure(self, pin=None, count=None, order=None, brightness=None):
        """Change settings. On a failed reopen the old settings are restored."""
        with self.lock:
            old = (self.pin, self.count, self.order)
            if brightness is not None:
                self.brightness = max(0, min(255, int(brightness)))
                self.px.brightness = self.brightness / 255
            if pin is not None and pin not in PINS:
                raise ValueError(f'pin must be one of {PINS}')
            if order is not None and order not in ORDERS:
                raise ValueError(f'order must be one of {ORDERS}')
            if count is not None and not 1 <= int(count) <= 64:
                raise ValueError('count must be 1..64')
            if pin is not None or count is not None or order is not None:
                self.pin = pin or self.pin
                self.count = int(count) if count is not None else self.count
                self.order = order or self.order
                try:
                    self._open()
                except RuntimeError:
                    self.pin, self.count, self.order = old
                    try:
                        self._open()
                    except RuntimeError as e:
                        self.error = str(e)
                    raise

    # ---- commands ----
    def set_color(self, led, color):
        """led=None sets all. Switches to static mode."""
        color = tuple(max(0, min(255, int(c))) for c in color)
        with self.lock:
            if led is not None and not 0 <= led < self.count:
                raise ValueError(f'led must be 0..{self.count - 1}')
            self.mode = 'static'
            if led is None:
                self.colors = [color] * self.count
            else:
                self.colors[led] = color

    def set_mode(self, mode, color=None, speed=None):
        if mode not in MODES:
            raise ValueError(f'mode must be one of {MODES}')
        with self.lock:
            self.mode = mode
            if speed is not None:
                self.speed = max(1, min(10, int(speed)))
            if color is not None and mode == 'chase':
                self.chase_color = tuple(max(0, min(255, int(c))) for c in color)

    def state(self):
        with self.lock:
            return {'names': NAMES[:self.count] + [str(i) for i in range(len(NAMES), self.count)],
                    'count': self.count, 'colors': [list(c) for c in self.colors],
                    'frame': [list(c) for c in self.frame], 'mode': self.mode,
                    'speed': self.speed, 'brightness': self.brightness, 'pin': self.pin,
                    'order': self.order, 'sim': self.sim, 'error': self.error,
                    'pins': PINS, 'orders': ORDERS, 'modes': MODES}

    def close(self):
        self.running = False
        time.sleep(0.1)
        with self.lock:
            try:
                self.px.fill(OFF)
                self.px.show()
                self.px.deinit()
            except Exception:
                pass

    # ---- render loop ----
    def _render(self, t):
        n, rate = self.count, self.speed
        if self.mode == 'rainbow':
            return [wheel(i * 255 // n + t * rate * 25) for i in range(n)]
        if self.mode == 'chase':
            on = int(t * rate * 1.5) % n
            return [self.chase_color if i == on else OFF for i in range(n)]
        if self.mode == 'blink':
            lit = int(t * rate * 0.8) % 2 == 0
            return list(self.colors) if lit else [OFF] * n
        if self.mode == 'breathe':
            k = (1 + math.sin(t * rate * 0.6 - math.pi / 2)) / 2
            return [scale(c, k) for c in self.colors]
        if self.mode == 'test':  # all LEDs: red, green, blue, white, repeat
            return [TEST_COLORS[int(t * rate * 0.4) % len(TEST_COLORS)]] * n
        return list(self.colors)

    def _loop(self):
        while self.running:
            with self.lock:
                try:
                    frame = self._render(time.monotonic())
                    for i, c in enumerate(frame):
                        self.px[i] = c
                    self.px.show()
                    self.frame = frame
                    if self.error and not self.error.startswith('cannot'):
                        self.error = None
                except Exception as e:
                    self.error = f'show failed: {e}'
                animating = self.mode != 'static'
            time.sleep(0.03 if animating else 0.2)
