
# Test dashboard

A local web page for testing the stack: send ROS messages with buttons and watch what
comes back.

It is separate from the machine's code. It is not a ROS package, nothing else depends on
it, and it only uses ROS to talk to the other nodes. Deleting this folder removes it.

```
browser  ◄─HTTP─►  server.py (ROS node "test_dashboard")  ◄─ROS─►  teensy_node ◄─USB─► Teensy
                                                                   brain, clip_player
```

## On the Mac (simulation)

Start Docker, then from the project root:

```bash
tools/dashboard/run_sim.sh                      # the whole show, from the first scene
tools/dashboard/run_sim.sh --scene armed_button # start at one scene
tools/dashboard/run_sim.sh --no-brain           # only the fake Teensy, to drive it by hand
```

Open <http://localhost:8765>: the **machine view** (`machine.html`), a picture of the machine.

- **Inputs:** click and hold the buttons, the keypad, the green button inside and the bill
  slot; click a lever to pull it or put it back; drag the sliders. The person buttons set
  what the camera would report.
- **Outputs, live:** the button lights and lamps (with their pulse), the LED strip, the LED
  matrix (drawn with matrix_node's own fonts and layout), the two actuators (the position is
  an estimate from the commands), the dollar motor, the magnet and the marble solenoid.
- **Screen and speaker:** the page plays each clip the brain asks for, with its video and
  sound, and tells the brain when it ends, so the show keeps its real timing. Screen text
  from the brain (`/screen/text`, e.g. the "Sliders" pointer) is drawn over the picture. Click
  **Sound on** to hear it (browsers start muted). Keep one tab open: every open tab plays.
  With no machine view open, each clip lasts 2 s.
- **What happened:** a timeline of scene changes, inputs, outputs, clips and warnings.
- The fake Teensy answers each timed run (actuator, motor, solenoid) with `DONE` when it
  would have ended, as the real one does.

The old component-by-component page is at <http://localhost:8765/classic>.
In simulation the dashboard serves `/play_clip` itself (`server.py --sim`), so the launch
file starts without clip_player (`clip_player:=false`).

## On the Pi (real hardware)

**Safety first:** this page moves real hardware. Clear moving parts before using it. The
`STOP` button turns everything off, **including the magnet**, and needs the dashboard,
ROS and USB to all be working. It is not an emergency stop: keep a way to cut 12 V.
Closing the page does not turn anything off.

### One command

In a terminal on the Pi's desktop, from the project folder:

```bash
tools/dashboard/run_pi.sh
```

It builds the code, starts `teensy_node`, `clip_player` and the dashboard, and opens the
page on the Pi's monitor. `Ctrl+C` stops what it started. It does not update the code
(`git pull`) or upload Teensy firmware.

You can run it again at any time. It first stops an old dashboard, robot nodes that are
already running (including ones from `pixi run deploy`) and any program holding the
Teensy port, such as a serial monitor. Do not run it during a firmware upload. With
`--attach`, only an old dashboard is stopped.

| Option | Effect |
|---|---|
| `--brain` | Run the whole stack, brain included |
| `--camera` | Also run `camera_node` (the page's Camera panel), e.g. to calibrate it. `--brain` always has the camera on, but it detects people only in intro and press_button (the page's Camera panel shows Detection on/off); calibrate there |
| `--attach` | Only the dashboard, for a stack that is already running (e.g. `pixi run deploy`) |
| `--no-build` | Skip the build |
| `--open` | Open the page in a browser on the Pi's monitor (off by default) |
| `--host ADDR` | Address to listen on. Default `0.0.0.0` = every network the Pi is on |
| `--local` | Listen on the Pi only; reach it through an SSH tunnel (see below) |

`--attach` relies on both being in the same ROS setup (user and `ROS_DOMAIN_ID`).

### By hand

The same thing step by step, if the script does not work:

1. Build, then start the nodes you want to test. For the hardware alone, start only
   `teensy_node`, so the brain cannot send commands at the same time:

   ```bash
   pixi run build
   ```

   ```bash
   pixi run --frozen bash -c 'source install/setup.bash && ros2 run fun_hardware teensy_node --ros-args -r __node:=teensy -p use_sim:=false -p port:=/dev/ttyACM0'
   ```

   For the whole stack, use `pixi run deploy` instead.

2. In a second terminal on the Pi:

   ```bash
   pixi run --frozen bash -c 'source install/setup.bash && python3 tools/dashboard/server.py'
   ```

3. In the Pi's own browser, open <http://localhost:8765>. From a laptop, first open an SSH
   tunnel (replace `user@pi`), then open the same address on the laptop:

   ```bash
   ssh -L 8765:localhost:8765 user@pi
   ```

`run_pi.sh` listens on the network by default, so **anyone on that network can drive the
hardware**, with no password. Open the address it prints on your computer, and only use a
network you trust. For `--local`, or when running `server.py` yourself (it defaults to this
computer only), use the tunnel above.

## Reading the results

| What you see | What it shows |
|---|---|
| Blue log line | The page asked to send a message |
| "nothing but the dashboard is listening" | No other node was subscribed to that topic |
| Grey `last:` text / grey log line | The message appeared on the ROS topic. This does **not** mean the Teensy got it |
| `[SIM] would send to Teensy: ...` | `teensy_node` translated it (simulation) |
| `Teensy: OK ...` | The real Teensy accepted the command. It does not prove the part moved |
| `Teensy: ERR ...` | The real Teensy rejected a command |
| Input tiles, sliders, keypad | Input reported by `teensy_node` |

- **Fake Teensy lines** only work when `teensy_node` is in simulation mode.
- **Snapshot** reads buttons, halls and sliders. It does not include the keypad.
- With the brain running, both it and the page can command the same outputs.

## Keeping it up to date

The list of topics is in `topic_table()` in `server.py`, and the controls are in
`index.html`. If a topic or message changes, update both. The server needs no packages
beyond what the ROS setup already has, and the page loads nothing from the internet.
