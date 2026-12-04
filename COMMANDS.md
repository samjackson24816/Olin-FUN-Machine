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

## First time on a Pi

1. `pixi run build`
2. `pixi run setup-pi`
3. `pixi run deploy`

## On a Mac (simulation, no hardware)

```bash
cd docker
docker compose --profile sim run --rm sim bash
```

Then, inside the container:

```bash
cd /ws && colcon build && source install/setup.bash
ros2 launch fun_bringup scenes.launch.xml
```
