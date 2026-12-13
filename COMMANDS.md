# Commands

Run these from the repo folder on the Pi. They are defined in `pixi.toml`.

| Command | What it does |
|---|---|
| `pixi run build` | Build everything |
| `pixi run clean` | Delete the build, so the next build starts fresh |
| `pixi run test` | Build, then run the tests |
| `pixi run deploy` | Build, flash the Teensy, and run the machine |
| `pixi run deploy --no-upload` | Same, without flashing the Teensy |
| `pixi run upload-teensy` | Flash the Teensy only |
| `pixi run setup-pi` | One time only: lets the button LEDs run (asks for the sudo password) |
| `pixi run install-services` | One time only: run the show as a service at boot (see below) |
| `pixi run show-stop` / `show-start` / `show-restart` | Stop, start or restart the show service |
| `pixi run show-logs` | Follow the show service's log |

## First time on a Pi

1. `pixi run build`
2. `pixi run setup-pi` (also installs `mpv`, which plays the audio and video)
3. `pixi run deploy`

## The show as a service (at boot, hold-to-restart)

After `pixi run install-services`, the Pi runs the show by itself:

- Every start (boot, restart or crash) pulls the checked-out branch, builds, and starts the show
  in the **reboot** scene: quiet and dark, only the spare button glowing white. The machine can
  stay there as long as you like.
- **Press and let go of the spare button** there to start the show (`intro`).
- **Hold the spare button 5 s**, in any scene: the button flashes red, the matrix says RESTART,
  and the show stops, then pulls, builds and starts again in the reboot scene.
- Until the show is up, the **Pi's screen says what is happening** in white text on black:
  STARTING UP, RESTARTING, DOWNLOADING NEW CODE, BUILDING (with the commit), BUILD FAILED,
  NO TEENSY, then STARTING THE SHOW (with the commit). If the screen is blank and the spare
  button is not lit, the service is not running: check `pixi run show-logs`.
- `fun-autobuild` also pulls and builds new commits every 30 s, so a restart is quick. It
  never restarts the show by itself.
- Teensy firmware is not uploaded automatically (that needs 12 V off): `pixi run upload-teensy`.
- `pixi run deploy` and `tools/dashboard/run_pi.sh` stop the service first.
  Start it again with `pixi run show-start`.

## Voice lines, videos and sounds

`config/clips.yaml` (in `src/fun_hardware`) maps each clip ID the scenes use to a file in
`clipped_footage/`. List several files for a clip ID to have one picked at random each time.
`pixi run deploy` plays the real files through the USB audio adapter.
To hear them on a Mac while the Teensy is faked, install `mpv` and add `clips_sim:=false` to the
launch command below.

## On a Mac (simulation, no hardware)

Start Docker, run for example `tools/dashboard/run_sim.sh --scene armed_button` (or no
`--scene` for the whole show) and open <http://localhost:8765>. It shows the machine, plays
the clips with sound, and you click the buttons. See `tools/dashboard/README.md`.

By hand:

```bash
cd docker
docker compose --profile sim run --rm sim bash
```

Then, inside the container:

```bash
cd /ws && colcon build && source install/setup.bash
ros2 launch fun_bringup scenes.launch.xml
```
