# Olin FUN Machine

An interactive prank machine: a Raspberry Pi runs the "brain" (ROS 2), and a Teensy 4.1
reads the buttons, sliders and sensors and drives the motors and lights.
What the machine does, scene by scene, is in [docs/Script.md](docs/Script.md).

## Teensy: where to look

**Start at [docs/pi-teensy-protocol.md](docs/pi-teensy-protocol.md).** It holds the protocol, device IDs and limits (pin numbers are in
[firmware/teensy/pins.h](firmware/teensy/pins.h)),
and links to the wiring diagram and firmware.

## Quick start (simulation on the Mac)

```bash
colima start
cd docker
docker compose --profile sim run --rm sim bash

# inside the container
cd /ws && colcon build && source install/setup.bash
ros2 launch fun_bringup scenes.launch.xml
```