# Olin FUN Machine

An interactive prank machine: a Raspberry Pi runs the "brain" (ROS 2), and a Teensy 4.1
reads the buttons, sliders and sensors and drives the motors and lights.
What the machine does, scene by scene, is in [docs/Script.md](docs/Script.md).

**Build and run commands: [COMMANDS.md](COMMANDS.md).**

# Github protocol

We test rapid changes on the "dev" branch, and push validated full code versions to this branch.  Every commit on "main" should be able to be checked out and run with no issues on the target machine.
