#!/usr/bin/env python3
"""Interactive console for the four button NeoPixels, run directly on the Pi.

    ./run.sh                 (or: sudo python3 led_console.py)
    ./run.sh --pin D18       (default pin is D21)

Type commands at the prompt; the LEDs hold their colour until you change them or quit.
Type `help` for the list. LED ids: 0 Yes, 1 Blue, 2 No, 3 Spare (chain order).
"""

import argparse
import sys
import threading
import time

try:
    import board
    import neopixel
except ImportError:
    sys.exit('Missing libraries: sudo pip3 install --break-system-packages '
             'adafruit-circuitpython-neopixel rpi_ws281x adafruit-blinka')

NAMES = ['yes', 'no', 'blue', 'spare']
COLORS = {'red': (255, 0, 0), 'green': (0, 255, 0), 'blue': (0, 0, 255), 'white': (255, 255, 255),
          'yellow': (255, 200, 0), 'orange': (255, 100, 0), 'cyan': (0, 255, 255),
          'magenta': (255, 0, 255), 'purple': (128, 0, 255), 'pink': (255, 80, 120),
          'off': (0, 0, 0), 'black': (0, 0, 0)}

HELP = """\
  <color>              all LEDs, e.g.  red   white   #ff8800   255 128 0
  <id> <color>         one LED, e.g.   0 green   2 #0000ff   spare 255 0 255
                       (ids: 0/yes  1/no  2/blue  3/spare)
  off                  all LEDs off
  rainbow              animated rainbow         chase [color]   chase one LED around
  bright <0-255>       brightness               pin <D21|D18|D12>  switch data pin
  order <GRB|RGB>      pixel colour order       count <n>       number of LEDs
  status               show current settings    help            this text
  quit                 turn everything off and exit
Colors: """ + ', '.join(c for c in COLORS if c not in ('off', 'black'))


def wheel(pos):
    pos %= 255
    if pos < 85:
        return (255 - pos * 3, pos * 3, 0)
    if pos < 170:
        pos -= 85
        return (0, 255 - pos * 3, pos * 3)
    pos -= 170
    return (pos * 3, 0, 255 - pos * 3)


def parse_color(tokens):
    if len(tokens) == 1:
        t = tokens[0].lower()
        if t in COLORS:
            return COLORS[t]
        h = t.lstrip('#')
        if len(h) == 6:
            try:
                return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))
            except ValueError:
                return None
    if len(tokens) == 3:
        try:
            v = tuple(int(x) for x in tokens)
        except ValueError:
            return None
        if all(0 <= x <= 255 for x in v):
            return v
    return None


def parse_led(token, count):
    t = token.lower()
    if t in NAMES:
        return NAMES.index(t)
    if t.isdigit() and int(t) < count:
        return int(t)
    return None


class Strip:
    """Owns the pixels. A worker thread re-sends the frame so the LEDs hold and animate."""

    def __init__(self, pin, count, brightness, order):
        self.lock = threading.Lock()
        self.pin_name, self.count, self.brightness, self.order = pin, count, brightness, order
        self.colors = [(0, 0, 0)] * count
        self.mode, self.chase_color = 'static', (0, 255, 255)
        self.px = None
        self.open()
        self.running = True
        threading.Thread(target=self.loop, daemon=True).start()

    def open(self):
        with self.lock:
            if self.px is not None:
                self.px.fill((0, 0, 0))
                self.px.show()
                self.px.deinit()
            pin = getattr(board, self.pin_name)
            self.px = neopixel.NeoPixel(pin, self.count, brightness=self.brightness / 255,
                                        auto_write=False, pixel_order=getattr(neopixel, self.order))
            self.colors = (self.colors + [(0, 0, 0)] * self.count)[:self.count]

    def loop(self):
        step = 0
        while self.running:
            with self.lock:
                if self.mode == 'rainbow':
                    for i in range(self.count):
                        self.px[i] = wheel(i * 255 // self.count + step)
                elif self.mode == 'chase':
                    for i in range(self.count):
                        self.px[i] = self.chase_color if i == (step // 6) % self.count else (0, 0, 0)
                else:
                    for i, c in enumerate(self.colors):
                        self.px[i] = c
                self.px.show()
            step += 3
            time.sleep(0.03 if self.mode != 'static' else 0.25)

    def set(self, led, color):
        self.mode = 'static'
        with self.lock:
            if led is None:
                self.colors = [color] * self.count
            else:
                self.colors[led] = color

    def close(self):
        self.running = False
        time.sleep(0.1)
        with self.lock:
            self.px.fill((0, 0, 0))
            self.px.show()
            self.px.deinit()


def handle(strip, line):
    """Returns False to quit."""
    tokens = line.split()
    if not tokens:
        return True
    cmd = tokens[0].lower()
    arg = tokens[1:]
    if cmd in ('quit', 'exit', 'q'):
        return False
    if cmd in ('help', '?', 'h'):
        print(HELP)
    elif cmd == 'status':
        print(f'  pin {strip.pin_name}, {strip.count} LEDs, order {strip.order}, '
              f'brightness {strip.brightness}, mode {strip.mode}, colours {strip.colors}')
    elif cmd == 'rainbow':
        strip.mode = 'rainbow'
    elif cmd == 'chase':
        if arg:
            c = parse_color(arg)
            if c is None:
                print('  bad colour')
                return True
            strip.chase_color = c
        strip.mode = 'chase'
    elif cmd == 'bright' and len(arg) == 1 and arg[0].isdigit():
        strip.brightness = min(255, int(arg[0]))
        strip.open()
    elif cmd == 'order' and len(arg) == 1 and arg[0].upper() in ('GRB', 'RGB'):
        strip.order = arg[0].upper()
        strip.open()
    elif cmd == 'count' and len(arg) == 1 and arg[0].isdigit() and int(arg[0]) > 0:
        strip.count = int(arg[0])
        strip.open()
    elif cmd == 'pin' and len(arg) == 1:
        old = strip.pin_name
        strip.pin_name = arg[0].upper()
        try:
            strip.open()
        except Exception as e:  # bad/unsupported pin: go back
            print(f'  cannot use {strip.pin_name}: {e}')
            strip.pin_name = old
            strip.open()
    else:
        color = parse_color(tokens)
        if color is not None:
            strip.set(None, color)
            return True
        led = parse_led(tokens[0], strip.count)
        color = parse_color(arg) if led is not None else None
        if color is None:
            print("  didn't understand that. Type `help`.")
        else:
            strip.set(led, color)
    return True


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--pin', default='D21')
    ap.add_argument('--count', type=int, default=4)
    ap.add_argument('--brightness', type=int, default=255, help='0..255 (default 255)')
    ap.add_argument('--order', default='RGB', choices=['GRB', 'RGB'])  # the machine's pixels are RGB
    args = ap.parse_args()

    strip = Strip(args.pin, args.count, args.brightness, args.order)
    print(f'Button LED console. Pin {args.pin}, {args.count} LEDs. Type `help`; `quit` to exit.')
    strip.set(None, (255, 255, 255))
    print('LEDs start white so you can see them.')
    try:
        while handle(strip, input('led> ')):
            pass
    except (KeyboardInterrupt, EOFError):
        print()
    finally:
        strip.close()
        print('LEDs off. Bye.')


if __name__ == '__main__':
    main()
