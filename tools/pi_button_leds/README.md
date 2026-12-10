# Pi button LEDs

Standalone tools for driving the four button NeoPixels (Yes, Blue, No, Spare) straight from
the Raspberry Pi instead of the Teensy. No ROS, pixi, Docker or Teensy. Deleting this folder
removes it.

```
Pi GPIO21 (physical pin 40) ──► [3.3V→5V level shifter] ──► button NeoPixels (chain order 0..3)
```

LED ids, in chain order: 0 Yes, 1 Blue, 2 No, 3 Spare (the same as `button_leds` in
`src/fun_bringup/launch/scenes.launch.xml`). The pixels are RGB.

| File | What it is |
|---|---|
| `dashboard_server.py`, `dashboard.html`, `run_dashboard.sh`, `ledlib.py` | Web dashboard: see the buttons live, pick colours per LED, run functions, change pin/brightness/colour order. |
| `led_console.py`, `run.sh` | Interactive console. Type colours, hold them as long as needed. |
| `pi_button_leds.py` | Guided test: each LED, colours, chase, rainbow, stress. Asks y/n. |

## Wiring

- Data to GPIO21 (the console default; use `--pin D18` or `D12` for others). A level shifter
  (74AHCT125) is strongly recommended.
- Pixel ground must be common with a Pi ground pin. Power the pixels from 5V, not the Pi's 3.3V.
- Don't run this while another program (such as the LED matrix library) uses the same PWM/PCM
  hardware. Onboard audio is off in `/boot/firmware/config.txt`, which avoids the GPIO18 clash.

## One-time setup on the Pi

```bash
sudo pip3 install --break-system-packages adafruit-circuitpython-neopixel rpi_ws281x adafruit-blinka
```

## Run it on the Pi

NeoPixels need root, so `sudo` asks for a password.

```bash
cd ~/Olin-FUN-Machine/tools/pi_button_leds
./run.sh                        # console, LEDs start white, runs until you type `quit`
sudo python3 pi_button_leds.py --pin D21     # guided test
```

Console commands: `red`, `#ff8800`, `255 128 0` (all LEDs); `1 green`, `spare 255 0 255`
(one LED); `rainbow`, `chase [color]`, `bright 0-255`, `pin D18`, `order RGB`, `count N`,
`status`, `help`, `quit`.

## Dashboard

On the Pi (needs sudo for the LEDs):

```bash
cd ~/Olin-FUN-Machine/tools/pi_button_leds
./run_dashboard.sh                 # add --pin D18 etc. if needed
```

Open `http://<pi address>:8766` in any browser (over Tailscale: `http://100.90.58.89:8766`).
Click a button circle to colour just that LED, or "All". Functions: static, rainbow, chase,
blink, breathe, test (red/green/blue/white). The page shows what the server is sending, not a
reading from the LEDs, so check the real buttons too. There is no login and it listens on every
network interface, so use it only on networks you trust. Ctrl-C stops it and turns the LEDs off.

To try the page on a Mac with no LEDs: `./run_dashboard.sh --sim`, then open
<http://localhost:8766>. Only one program can drive the LEDs at a time, so stop
`led_console.py` before starting the dashboard.

## From a Mac over Tailscale

```bash
scp -r tools/pi_button_leds pi@100.90.58.89:~/
ssh -t pi@100.90.58.89 '~/pi_button_leds/run.sh'
```

## If nothing lights

Check, in order: common ground, 5V on the first button, data on the first button's DIN (not
DOUT), a level shifter, then try `--pin D18`. If the colours are wrong, `order GRB`.
