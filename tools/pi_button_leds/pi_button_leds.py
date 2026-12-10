#!/usr/bin/env python3
"""Drive the four button NeoPixels (Yes, Blue, No, Spare) straight from a Raspberry Pi.

Standalone: no ROS, no Teensy. Pi 3/4 on Raspberry Pi OS.

Setup (once, on the Pi):
    sudo pip3 install adafruit-circuitpython-neopixel rpi_ws281x adafruit-blinka

Run (NeoPixels on the Pi need root for the PWM/DMA hardware):
    sudo python3 pi_button_leds.py                 # guided test, GPIO21
    sudo python3 pi_button_leds.py --pin D12       # another pin
    sudo python3 pi_button_leds.py --test colors   # one test only
    sudo python3 pi_button_leds.py --set 0 0 255 0 # LED 0 solid green for 10s (--hold N), then exit

Wiring: data -> GPIO21 (board.D21, physical pin 40) through a 3.3V->5V level shifter
(e.g. 74AHCT125) if you can; common ground with the button power supply is REQUIRED.
Do not power the pixels from the Pi's 3.3V pin.

LED IDs, chain order (as on the machine, see button_leds in scenes.launch.xml):
0 Yes, 1 Blue, 2 No, 3 Spare. The pixels are RGB.
The LED matrix also uses GPIO pins: D18 and D10 may collide with it.
"""

import argparse
import sys
import time

try:
    import board
    import neopixel
except ImportError:
    sys.exit('Missing libraries. Run: sudo pip3 install adafruit-circuitpython-neopixel '
             'rpi_ws281x adafruit-blinka')

NAMES = ['Yes', 'No', 'Blue', 'Spare']
COLORS = {'red': (255, 0, 0), 'green': (0, 255, 0), 'blue': (0, 0, 255),
          'white': (255, 255, 255), 'yellow': (255, 200, 0), 'cyan': (0, 255, 255),
          'magenta': (255, 0, 255)}


def wheel(pos):
    pos %= 255
    if pos < 85:
        return (255 - pos * 3, pos * 3, 0)
    if pos < 170:
        pos -= 85
        return (0, 255 - pos * 3, pos * 3)
    pos -= 170
    return (pos * 3, 0, 255 - pos * 3)


def ask(prompt):
    """y/n question. Returns True for yes."""
    return input(f'{prompt} [y/n] ').strip().lower().startswith('y')


class Result:
    def __init__(self):
        self.rows = []

    def record(self, name, ok, note=''):
        self.rows.append((name, ok, note))
        print(f"  -> {'PASS' if ok else 'FAIL'} {name} {note}")


def test_each(px, count, res):
    print('\nTEST each: one LED at a time, white, in chain order.')
    for i in range(count):
        px.fill((0, 0, 0))
        px[i] = (255, 255, 255)
        px.show()
        ok = ask(f'  Is ONLY the {NAMES[i] if i < len(NAMES) else i} button (LED {i}) lit?')
        res.record(f'each LED {i}', ok)
    px.fill((0, 0, 0))
    px.show()


def test_colors(px, count, res):
    print('\nTEST colors: all LEDs show each colour. Checks the colour order (GRB vs RGB).')
    for name in ('red', 'green', 'blue', 'white'):
        px.fill(COLORS[name])
        px.show()
        ok = ask(f'  Do all buttons look {name.upper()}?')
        res.record(f'colour {name}', ok, '' if ok else '(wrong? try --order RGB / GRB)')
    px.fill((0, 0, 0))
    px.show()


def test_chase(px, count, res):
    print('\nTEST chase: Yes -> No -> Blue -> Spare, three laps.')
    for _ in range(3):
        for i in range(count):
            px.fill((0, 0, 0))
            px[i] = COLORS['cyan']
            px.show()
            time.sleep(0.4)
    px.fill((0, 0, 0))
    px.show()
    res.record('chain order', ask('  Did it go Yes, No, Blue, Spare with no skips or flicker?'))


def test_rainbow(px, count, res):
    print('\nTEST rainbow: 6 seconds. Watch for flicker or wrong first-LED colour.')
    end = time.monotonic() + 6
    step = 0
    while time.monotonic() < end:
        for i in range(count):
            px[i] = wheel(i * 255 // count + step)
        px.show()
        step += 4
        time.sleep(0.02)
    px.fill((0, 0, 0))
    px.show()
    res.record('rainbow smooth', ask('  Smooth, no flicker or random colours?'))


def test_stress(px, count, res):
    print('\nTEST stress: 10 seconds of rapid colour changes (checks signal integrity).')
    end = time.monotonic() + 10
    n = 0
    while time.monotonic() < end:
        px.fill(wheel(n * 7))
        px.show()
        n += 1
    px.fill((0, 0, 0))
    px.show()
    res.record('stress', ask(f'  {n} updates done. Any glitches or stuck LEDs?') is False)


TESTS = {'each': test_each, 'colors': test_colors, 'chase': test_chase,
         'rainbow': test_rainbow, 'stress': test_stress}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument('--pin', default='D21', help='board pin name: D21 (default, as wired), D12, D18, D10 (SPI)')
    ap.add_argument('--count', type=int, default=4, help='number of button LEDs (default 4)')
    ap.add_argument('--brightness', type=int, default=255, help='0..255 (default 255)')
    ap.add_argument('--order', default='RGB', choices=['GRB', 'RGB', 'GRBW', 'RGBW'],
                    help='pixel colour order (default RGB, as on the machine)')
    ap.add_argument('--test', choices=['all'] + list(TESTS), default='all')
    ap.add_argument('--set', nargs=4, type=int, metavar=('ID', 'R', 'G', 'B'),
                    help='set one LED, hold it for --hold seconds, then turn off')
    ap.add_argument('--hold', type=float, default=10, help='seconds --set holds the colour (0 = until Ctrl-C)')
    args = ap.parse_args()

    pin = getattr(board, args.pin, None)
    if pin is None:
        sys.exit(f'No such pin board.{args.pin}')
    order = getattr(neopixel, args.order)
    px = neopixel.NeoPixel(pin, args.count, brightness=args.brightness / 255,
                           auto_write=False, pixel_order=order)

    if args.set:
        i, r, g, b = args.set
        px.fill((0, 0, 0))
        px[i] = (r, g, b)
        px.show()
        print(f'LED {i} = {r},{g},{b} for {args.hold}s (the library turns pixels off on exit)')
        if args.hold > 0:
            time.sleep(args.hold)
        else:  # run until Ctrl-C / kill, re-sending the frame so glitches self-heal
            try:
                while True:
                    px.show()
                    time.sleep(0.5)
            except KeyboardInterrupt:
                pass
        return

    print(f'Button LEDs: pin board.{args.pin}, {args.count} LEDs, order {args.order}, '
          f'brightness {args.brightness}/255')
    res = Result()
    try:
        for name, fn in TESTS.items():
            if args.test in ('all', name):
                fn(px, args.count, res)
    except KeyboardInterrupt:
        print('\nInterrupted.')
    finally:
        px.fill((0, 0, 0))
        px.show()

    print('\nSUMMARY')
    for name, ok, note in res.rows:
        print(f"  {'PASS' if ok else 'FAIL'}  {name} {note}")
    sys.exit(0 if all(ok for _, ok, _ in res.rows) else 1)


if __name__ == '__main__':
    main()
